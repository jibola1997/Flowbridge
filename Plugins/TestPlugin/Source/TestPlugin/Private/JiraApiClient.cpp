#include "JiraApiClient.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Misc/Base64.h"
#include "GenericPlatform/GenericPlatformHttp.h"

FJiraApiClient::FJiraApiClient()
    : bIsConnected(false)
{
}

FJiraApiClient::~FJiraApiClient()
{
    Disconnect();
}

bool FJiraApiClient::Connect(const FString& ServerUrl, const FString& Email, const FString& Token)
{
    if (ServerUrl.IsEmpty() || Email.IsEmpty() || Token.IsEmpty())
    {
        return false;
    }
    
    // Store connection details
    ConnectedServerUrl = ServerUrl;
    ConnectedEmail = Email;
    ConnectedToken = Token;
    bIsConnected = true;
    
    UE_LOG(LogTemp, Warning, TEXT("Jira API Client connected to: %s"), *ServerUrl);
    
    return true;
}

void FJiraApiClient::Disconnect()
{
    bIsConnected = false;
    ConnectedServerUrl.Empty();
    ConnectedEmail.Empty();
    ConnectedToken.Empty();
}

void FJiraApiClient::GetCurrentSprintTasks(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Original working JQL for current sprint tasks
    FString JQL = FString::Printf(TEXT("assignee = currentUser() AND project = %s AND sprint in openSprints() AND status NOT IN ('Resolved', 'Closed', 'Done') ORDER BY status ASC, updated DESC"), *CurrentProjectKey);
    FString EncodedJQL = FGenericPlatformHttp::UrlEncode(JQL);
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/search?jql=%s&maxResults=50"), *ConnectedServerUrl, *EncodedJQL);
    
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            FString ErrorMsg = Response.IsValid() ? 
                FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : 
                TEXT("Network error");
            OnComplete.ExecuteIfBound(false, ErrorMsg);
        }
    });
    
    HttpRequest->ProcessRequest();
}

// Add this new method to get current user info
void FJiraApiClient::GetCurrentUser(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/myself"), *ConnectedServerUrl);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            FString ErrorMsg = Response.IsValid() ? 
                FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : 
                TEXT("Network error");
            OnComplete.ExecuteIfBound(false, ErrorMsg);
        }
    });
    
    HttpRequest->ProcessRequest();
}

// Add this method to get current sprint
void FJiraApiClient::GetCurrentSprint(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Get active sprints for the current project
    FString RequestUrl = FString::Printf(TEXT("%s/rest/agile/1.0/board"), *ConnectedServerUrl);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([this, OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            // Parse boards and find the one for our project
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                const TArray<TSharedPtr<FJsonValue>>* BoardsArray;
                if (JsonObject->TryGetArrayField(TEXT("values"), BoardsArray) && BoardsArray->Num() > 0)
                {
                    // For now, use the first board. In a real implementation, you'd match by project
                    auto FirstBoard = (*BoardsArray)[0]->AsObject();
                    int32 BoardId = FirstBoard->GetIntegerField("id");
                    
                    // Now get sprints for this board
                    FString SprintUrl = FString::Printf(TEXT("%s/rest/agile/1.0/board/%d/sprint?state=active"), *ConnectedServerUrl, BoardId);
                    TSharedRef<IHttpRequest> SprintRequest = CreateAuthorizedRequest(SprintUrl);
                    
                    SprintRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bSuccess)
                    {
                        OnComplete.ExecuteIfBound(bSuccess && Resp.IsValid() && Resp->GetResponseCode() == 200, 
                                                 Resp.IsValid() ? Resp->GetContentAsString() : TEXT("Network error"));
                    });
                    
                    SprintRequest->ProcessRequest();
                    return;
                }
            }
            
            OnComplete.ExecuteIfBound(false, TEXT("No boards found"));
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Failed to get boards"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

// Add this method to add a task to current sprint
void FJiraApiClient::AddTaskToCurrentSprint(const FString& IssueKey, FOnJiraRequestComplete OnComplete)
{
    // First get the current sprint
    GetCurrentSprint(FOnJiraRequestComplete::CreateLambda([this, IssueKey, OnComplete](bool bSuccess, const FString& Response)
    {
        if (!bSuccess)
        {
            OnComplete.ExecuteIfBound(false, TEXT("Could not find current sprint"));
            return;
        }
        
        // Parse sprint response to get sprint ID
        TSharedPtr<FJsonObject> JsonObject;
        TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
        
        if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* SprintsArray;
            if (JsonObject->TryGetArrayField(TEXT("values"), SprintsArray) && SprintsArray->Num() > 0)
            {
                // Get the first active sprint
                auto FirstSprint = (*SprintsArray)[0]->AsObject();
                int32 SprintId = FirstSprint->GetIntegerField("id");
                
                // Add issue to sprint
                FString RequestUrl = FString::Printf(TEXT("%s/rest/agile/1.0/sprint/%d/issue"), *ConnectedServerUrl, SprintId);
                TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
                
                // Create JSON payload with issue keys
                TSharedPtr<FJsonObject> PayloadObject = MakeShareable(new FJsonObject);
                TArray<TSharedPtr<FJsonValue>> IssueArray;
                IssueArray.Add(MakeShareable(new FJsonValueString(IssueKey)));
                PayloadObject->SetArrayField(TEXT("issues"), IssueArray);
                
                FString JsonString;
                TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
                FJsonSerializer::Serialize(PayloadObject.ToSharedRef(), Writer);
                HttpRequest->SetContentAsString(JsonString);
                
                UE_LOG(LogTemp, Warning, TEXT("Adding %s to sprint %d with JSON: %s"), *IssueKey, SprintId, *JsonString);
                
                HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
                {
                    if (bWasSuccessful && Response.IsValid())
                    {
                        int32 ResponseCode = Response->GetResponseCode();
                        UE_LOG(LogTemp, Warning, TEXT("Add to sprint response code: %d"), ResponseCode);
                        UE_LOG(LogTemp, Warning, TEXT("Add to sprint response: %s"), *Response->GetContentAsString());
                        
                        if (ResponseCode == 204 || ResponseCode == 200)
                        {
                            OnComplete.ExecuteIfBound(true, TEXT("Added to sprint"));
                        }
                        else
                        {
                            OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
                        }
                    }
                    else
                    {
                        OnComplete.ExecuteIfBound(false, TEXT("Network error"));
                    }
                });
                
                HttpRequest->ProcessRequest();
                return;
            }
        }
        
        OnComplete.ExecuteIfBound(false, TEXT("No active sprints found"));
    }));
}

void FJiraApiClient::GetBacklogTasks(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Original working JQL for backlog tasks (not in any sprint)
    FString JQL = FString::Printf(TEXT("assignee = currentUser() AND project = %s AND sprint in openSprints() AND status NOT IN ('Resolved', 'Closed', 'Done') ORDER BY status ASC, updated DESC"), *CurrentProjectKey);
    FString EncodedJQL = FGenericPlatformHttp::UrlEncode(JQL);
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/search?jql=%s&maxResults=50"), *ConnectedServerUrl, *EncodedJQL);
    
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            FString ErrorMsg = Response.IsValid() ? 
                FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : 
                TEXT("Network error");
            OnComplete.ExecuteIfBound(false, ErrorMsg);
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::GetCompletedTasks(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Original working JQL for completed tasks
    FString JQL = FString::Printf(TEXT("assignee = currentUser() AND project = %s AND sprint in openSprints() AND status NOT IN ('Resolved', 'Closed', 'Done') ORDER BY status ASC, updated DESC"), *CurrentProjectKey);
    FString EncodedJQL = FGenericPlatformHttp::UrlEncode(JQL);
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/search?jql=%s&maxResults=15"), *ConnectedServerUrl, *EncodedJQL);
    
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            FString ErrorMsg = Response.IsValid() ? 
                FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : 
                TEXT("Network error");
            OnComplete.ExecuteIfBound(false, ErrorMsg);
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::GetTaskDetails(const FString& TaskKey, FOnTaskDetailsLoaded OnComplete)
{
      if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(TaskKey, TEXT("Not connected to Jira"));
        return;
    }
    
    // Include attachment field to get attachment URLs
    FString URL = FString::Printf(TEXT("%s/rest/api/2/issue/%s?fields=description,attachment"), *ConnectedServerUrl, *TaskKey);
    
    TSharedRef<IHttpRequest> Request = CreateAuthorizedRequest(URL);
    
    Request->OnProcessRequestComplete().BindLambda([OnComplete, TaskKey](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful) {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            FString ResponseBody = Response->GetContentAsString();
            UE_LOG(LogTemp, Warning, TEXT("GetTaskDetails Response: %s"), *ResponseBody);
            
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                TSharedPtr<FJsonObject> Fields = JsonObject->GetObjectField("fields");
                if (Fields.IsValid())
                {
                    FString Description;
                    if (Fields->HasField("description"))
                    {
                        auto DescValue = Fields->TryGetField("description");
                        if (DescValue.IsValid() && DescValue->Type != EJson::Null)
                        {
                            Description = DescValue->AsString();
                        }
                        else
                        {
                            Description = TEXT("No description available for this task.");
                        }
                    }
                    
                    // Log attachment URLs for debugging
                    if (Fields->HasField("attachment"))
                    {
                        TArray<TSharedPtr<FJsonValue>> Attachments = Fields->GetArrayField("attachment");
                        for (const auto& AttachmentValue : Attachments)
                        {
                            TSharedPtr<FJsonObject> Attachment = AttachmentValue->AsObject();
                            FString FileName = Attachment->GetStringField("filename");
                            FString ContentUrl = Attachment->GetStringField("content");
                            UE_LOG(LogTemp, Warning, TEXT("Attachment: %s -> %s"), *FileName, *ContentUrl);
                        }
                    }
                    
                    OnComplete.ExecuteIfBound(TaskKey, Description);
                    return;
                }
            }
        }
        OnComplete.ExecuteIfBound(TaskKey, TEXT("Failed to load task details"));
    });
    
    Request->ProcessRequest();
}

void FJiraApiClient::GetTaskComments(const FString& IssueKey, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s/comment?maxResults=50&orderBy=created"), 
        *ConnectedServerUrl, *IssueKey);
    
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            FString ErrorMsg = Response.IsValid() ? 
                FString::Printf(TEXT("HTTP %d"), Response->GetResponseCode()) : 
                TEXT("Comments network error");
            OnComplete.ExecuteIfBound(false, ErrorMsg);
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::GetTaskTransitions(const FString& IssueKey, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s/transitions"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid() && Response->GetResponseCode() == 200)
        {
            OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Failed to get transitions"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::TransitionTask(const FString& IssueKey, const FString& TransitionId, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s/transitions"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
    
    FString JsonString = CreateTransitionJson(TransitionId);
    HttpRequest->SetContentAsString(JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            if (ResponseCode == 204 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, TEXT("Transition successful"));
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::UpdateTaskEstimate(const FString& IssueKey, const FString& EstimateString, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("PUT"));
    
    FString JsonString = CreateEstimateJson(EstimateString);
    HttpRequest->SetContentAsString(JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            if (ResponseCode == 204 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, TEXT("Estimate updated"));
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::UpdateTaskReestimate(const FString& IssueKey, const FString& NewEstimateString, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/2/issue/%s"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("PUT"));
    
    FString JsonString = CreateReestimateJson(NewEstimateString);
    HttpRequest->SetContentAsString(JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            if (ResponseCode == 204 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, TEXT("Re-estimate updated"));
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::LogWorkToTask(const FString& IssueKey, const FString& TimeSpentString, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s/worklog"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
    
    FString JsonString = CreateWorklogJson(TimeSpentString);
    HttpRequest->SetContentAsString(JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            if (ResponseCode == 201 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, TEXT("Work logged"));
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

// Private helper methods

TSharedRef<IHttpRequest> FJiraApiClient::CreateAuthorizedRequest(const FString& Url, const FString& Verb)
{
    TSharedRef<IHttpRequest> HttpRequest = FHttpModule::Get().CreateRequest();
    HttpRequest->SetURL(Url);
    HttpRequest->SetVerb(Verb);
    SetupBasicAuth(HttpRequest);
    
    UE_LOG(LogTemp, Warning, TEXT("Created request for URL: %s"), *Url);
    
    return HttpRequest;
}

void FJiraApiClient::SetupBasicAuth(TSharedRef<IHttpRequest> Request)
{
    FString AuthString = ConnectedEmail + TEXT(":") + ConnectedToken;
    FString AuthHeaderValue = TEXT("Basic ") + FBase64::Encode(AuthString);
    Request->SetHeader(TEXT("Authorization"), AuthHeaderValue);
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    UE_LOG(LogTemp, Warning, TEXT("SetupBasicAuth - Email: %s"), *ConnectedEmail);
    UE_LOG(LogTemp, Warning, TEXT("SetupBasicAuth - Auth Header: %s"), *AuthHeaderValue);
}

FString FJiraApiClient::CreateTransitionJson(const FString& TransitionId)
{
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> TransitionObject = MakeShareable(new FJsonObject);
    TransitionObject->SetStringField(TEXT("id"), TransitionId);
    JsonObject->SetObjectField(TEXT("transition"), TransitionObject);
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    return JsonString;
}

FString FJiraApiClient::CreateEstimateJson(const FString& EstimateString)
{
    // Parse estimate to seconds
    int32 Seconds = 0;
    // Simple parsing - you might want to move this to a utility function
    if (EstimateString.EndsWith(TEXT("h")))
    {
        FString NumberPart = EstimateString.LeftChop(1);
        float Hours = FCString::Atof(*NumberPart);
        Seconds = FMath::RoundToInt(Hours * 3600.0f);
    }
    else if (EstimateString.EndsWith(TEXT("m")))
    {
        FString NumberPart = EstimateString.LeftChop(1);
        float Minutes = FCString::Atof(*NumberPart);
        Seconds = FMath::RoundToInt(Minutes * 60.0f);
    }
    
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> FieldsObject = MakeShareable(new FJsonObject);
    FieldsObject->SetNumberField(TEXT("originalEstimate"), Seconds);
    JsonObject->SetObjectField(TEXT("fields"), FieldsObject);
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    return JsonString;
}

FString FJiraApiClient::CreateReestimateJson(const FString& NewEstimateString)
{
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> UpdateObject = MakeShareable(new FJsonObject);
    TArray<TSharedPtr<FJsonValue>> TimeTrackingArray;
    
    TSharedPtr<FJsonObject> TimeTrackingEdit = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> EditObject = MakeShareable(new FJsonObject);
    EditObject->SetStringField(TEXT("originalEstimate"), NewEstimateString);
    TimeTrackingEdit->SetObjectField(TEXT("edit"), EditObject);
    
    TimeTrackingArray.Add(MakeShareable(new FJsonValueObject(TimeTrackingEdit)));
    UpdateObject->SetArrayField(TEXT("timetracking"), TimeTrackingArray);
    JsonObject->SetObjectField(TEXT("update"), UpdateObject);
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    return JsonString;
}

FString FJiraApiClient::CreateWorklogJson(const FString& TimeSpentString)
{
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    JsonObject->SetStringField(TEXT("timeSpent"), TimeSpentString);
    JsonObject->SetStringField(TEXT("comment"), TEXT("Time tracked via Unreal Engine plugin"));
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    return JsonString;
}

void FJiraApiClient::PostCommentToTask(const FString& IssueKey, const FString& CommentText, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue/%s/comment"), *ConnectedServerUrl, *IssueKey);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
    
    // Create comment JSON (simple text format)
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    
    // For new Jira, we need ADF format
    TSharedPtr<FJsonObject> BodyObject = MakeShareable(new FJsonObject);
    BodyObject->SetStringField(TEXT("type"), TEXT("doc"));
    BodyObject->SetNumberField(TEXT("version"), 1);
    
    TArray<TSharedPtr<FJsonValue>> ContentArray;
    TSharedPtr<FJsonObject> ParagraphObject = MakeShareable(new FJsonObject);
    ParagraphObject->SetStringField(TEXT("type"), TEXT("paragraph"));
    
    TArray<TSharedPtr<FJsonValue>> TextArray;
    TSharedPtr<FJsonObject> TextObject = MakeShareable(new FJsonObject);
    TextObject->SetStringField(TEXT("type"), TEXT("text"));
    TextObject->SetStringField(TEXT("text"), CommentText);
    TextArray.Add(MakeShareable(new FJsonValueObject(TextObject)));
    
    ParagraphObject->SetArrayField(TEXT("content"), TextArray);
    ContentArray.Add(MakeShareable(new FJsonValueObject(ParagraphObject)));
    BodyObject->SetArrayField(TEXT("content"), ContentArray);
    
    JsonObject->SetObjectField(TEXT("body"), BodyObject);
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    HttpRequest->SetContentAsString(JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            if (ResponseCode == 201 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, TEXT("Comment posted"));
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::CreateTask(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    CreateTaskWithProject(Summary, Description, IssueType, Priority, ProjectKey, OnComplete);
}

void FJiraApiClient::GetUserProjects(FOnJiraRequestComplete OnComplete)
{
 
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Try the simpler endpoint first - get all projects user has access to
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/project/search"), *ConnectedServerUrl);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl);
    
    UE_LOG(LogTemp, Warning, TEXT("Requesting projects from: %s"), *RequestUrl);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            UE_LOG(LogTemp, Warning, TEXT("GetUserProjects response code: %d"), ResponseCode);
            
            if (ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

void FJiraApiClient::CreateTaskWithAssignment(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, bool bAssignToMe, FOnJiraRequestComplete OnComplete)
{
  FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue"), *ConnectedServerUrl);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
    
    // Create the JSON payload
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> FieldsObject = MakeShareable(new FJsonObject);
    
    // Summary (required)
    FieldsObject->SetStringField(TEXT("summary"), Summary);
    
    // Description in ADF format (if provided)
    if (!Description.IsEmpty())
    {
        TSharedPtr<FJsonObject> DescriptionObject = MakeShareable(new FJsonObject);
        DescriptionObject->SetStringField(TEXT("type"), TEXT("doc"));
        DescriptionObject->SetNumberField(TEXT("version"), 1);
        
        TArray<TSharedPtr<FJsonValue>> ContentArray;
        TSharedPtr<FJsonObject> ParagraphObject = MakeShareable(new FJsonObject);
        ParagraphObject->SetStringField(TEXT("type"), TEXT("paragraph"));
        
        TArray<TSharedPtr<FJsonValue>> TextArray;
        TSharedPtr<FJsonObject> TextObject = MakeShareable(new FJsonObject);
        TextObject->SetStringField(TEXT("type"), TEXT("text"));
        TextObject->SetStringField(TEXT("text"), Description);
        TextArray.Add(MakeShareable(new FJsonValueObject(TextObject)));
        
        ParagraphObject->SetArrayField(TEXT("content"), TextArray);
        ContentArray.Add(MakeShareable(new FJsonValueObject(ParagraphObject)));
        DescriptionObject->SetArrayField(TEXT("content"), ContentArray);
        
        FieldsObject->SetObjectField(TEXT("description"), DescriptionObject);
    }
    
    // Issue Type
    TSharedPtr<FJsonObject> IssueTypeObject = MakeShareable(new FJsonObject);
    IssueTypeObject->SetStringField(TEXT("name"), IssueType);
    FieldsObject->SetObjectField(TEXT("issuetype"), IssueTypeObject);
    
    // Project
    TSharedPtr<FJsonObject> ProjectObject = MakeShareable(new FJsonObject);
    ProjectObject->SetStringField(TEXT("key"), ProjectKey);
    FieldsObject->SetObjectField(TEXT("project"), ProjectObject);
    
    JsonObject->SetObjectField(TEXT("fields"), FieldsObject);
    
    // Create the JSON string first
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    
    UE_LOG(LogTemp, Warning, TEXT("=== CREATING TASK ==="));
    UE_LOG(LogTemp, Warning, TEXT("Summary: %s"), *Summary);
    UE_LOG(LogTemp, Warning, TEXT("ProjectKey: %s"), *ProjectKey);
    UE_LOG(LogTemp, Warning, TEXT("AssignToMe: %s"), bAssignToMe ? TEXT("TRUE") : TEXT("FALSE"));
    UE_LOG(LogTemp, Warning, TEXT("Initial JSON: %s"), *JsonString);
    
    if (bAssignToMe)
    {
        // First get current user info to get the correct accountId
        FString UserUrl = FString::Printf(TEXT("%s/rest/api/3/myself"), *ConnectedServerUrl);
        TSharedRef<IHttpRequest> UserRequest = CreateAuthorizedRequest(UserUrl);
        
        UserRequest->OnProcessRequestComplete().BindLambda([this, JsonString, HttpRequest, OnComplete](FHttpRequestPtr UserReq, FHttpResponsePtr UserResp, bool bUserSuccess)
        {
            if (bUserSuccess && UserResp.IsValid() && UserResp->GetResponseCode() == 200)
            {
                // Parse user info to get accountId
                TSharedPtr<FJsonObject> UserJsonObject;
                TSharedRef<TJsonReader<>> UserReader = TJsonReaderFactory<>::Create(UserResp->GetContentAsString());
                
                if (FJsonSerializer::Deserialize(UserReader, UserJsonObject) && UserJsonObject.IsValid())
                {
                    FString AccountId = UserJsonObject->GetStringField("accountId");
                    FString DisplayName = UserJsonObject->GetStringField("displayName");
                    
                    UE_LOG(LogTemp, Warning, TEXT("Current user AccountId: %s"), *AccountId);
                    UE_LOG(LogTemp, Warning, TEXT("Current user DisplayName: %s"), *DisplayName);
                    
                    if (!AccountId.IsEmpty())
                    {
                        // Parse the original JSON and add assignee
                        TSharedPtr<FJsonObject> ModifiedJsonObject;
                        TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
                        
                        if (FJsonSerializer::Deserialize(Reader, ModifiedJsonObject) && ModifiedJsonObject.IsValid())
                        {
                            TSharedPtr<FJsonObject> ModifiedFieldsObject = ModifiedJsonObject->GetObjectField("fields");
                            
                            // Add assignee with accountId
                            TSharedPtr<FJsonObject> AssigneeObject = MakeShareable(new FJsonObject);
                            AssigneeObject->SetStringField(TEXT("accountId"), AccountId);
                            ModifiedFieldsObject->SetObjectField(TEXT("assignee"), AssigneeObject);
                            
                            // Serialize the modified JSON
                            FString ModifiedJsonString;
                            TSharedRef<TJsonWriter<>> ModifiedWriter = TJsonWriterFactory<>::Create(&ModifiedJsonString);
                            FJsonSerializer::Serialize(ModifiedJsonObject.ToSharedRef(), ModifiedWriter);
                            
                            UE_LOG(LogTemp, Warning, TEXT("Modified JSON with assignee: %s"), *ModifiedJsonString);
                            
                            HttpRequest->SetContentAsString(ModifiedJsonString);
                        }
                        else
                        {
                            UE_LOG(LogTemp, Error, TEXT("Failed to parse original JSON for modification"));
                            HttpRequest->SetContentAsString(JsonString); // Use original
                        }
                    }
                    else
                    {
                        UE_LOG(LogTemp, Warning, TEXT("No accountId found, creating task without assignee"));
                        HttpRequest->SetContentAsString(JsonString); // Use original without assignee
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Error, TEXT("Failed to parse user info response"));
                    HttpRequest->SetContentAsString(JsonString); // Use original without assignee
                }
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("Failed to get current user info, creating task without assignee"));
                HttpRequest->SetContentAsString(JsonString); // Use original without assignee
            }
            
            // Now execute the actual create task request
            HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
            {
                if (bWasSuccessful && Response.IsValid())
                {
                    int32 ResponseCode = Response->GetResponseCode();
                    UE_LOG(LogTemp, Warning, TEXT("Create task response code: %d"), ResponseCode);
                    UE_LOG(LogTemp, Warning, TEXT("Create task response body: %s"), *Response->GetContentAsString());
                    
                    if (ResponseCode == 201 || ResponseCode == 200)
                    {
                        OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
                    }
                    else
                    {
                        UE_LOG(LogTemp, Error, TEXT("Create task failed with HTTP %d: %s"), ResponseCode, *Response->GetContentAsString());
                        OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
                    }
                }
                else
                {
                    UE_LOG(LogTemp, Error, TEXT("Create task network error"));
                    OnComplete.ExecuteIfBound(false, TEXT("Network error"));
                }
            });
            
            HttpRequest->ProcessRequest();
        });
        
        UserRequest->ProcessRequest();
    }
    else
    {
        // Not assigning to anyone, just create the task
        HttpRequest->SetContentAsString(JsonString);
        
        HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
        {
            if (bWasSuccessful && Response.IsValid())
            {
                int32 ResponseCode = Response->GetResponseCode();
                UE_LOG(LogTemp, Warning, TEXT("Create task response code: %d"), ResponseCode);
                UE_LOG(LogTemp, Warning, TEXT("Create task response body: %s"), *Response->GetContentAsString());
                
                if (ResponseCode == 201 || ResponseCode == 200)
                {
                    OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
                }
                else
                {
                    UE_LOG(LogTemp, Error, TEXT("Create task failed with HTTP %d: %s"), ResponseCode, *Response->GetContentAsString());
                    OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
                }
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Create task network error"));
                OnComplete.ExecuteIfBound(false, TEXT("Network error"));
            }
        });
        
        HttpRequest->ProcessRequest();
    }
}

void FJiraApiClient::CreateTaskWithProject(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, FOnJiraRequestComplete OnComplete)
{
    FString RequestUrl = FString::Printf(TEXT("%s/rest/api/3/issue"), *ConnectedServerUrl);
    TSharedRef<IHttpRequest> HttpRequest = CreateAuthorizedRequest(RequestUrl, TEXT("POST"));
    
    // Create the JSON payload
    TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject);
    TSharedPtr<FJsonObject> FieldsObject = MakeShareable(new FJsonObject);
    
    // Summary (required)
    FieldsObject->SetStringField(TEXT("summary"), Summary);
    
    // Description in ADF format (if provided)
    if (!Description.IsEmpty())
    {
        // Create ADF format description
        TSharedPtr<FJsonObject> DescriptionObject = MakeShareable(new FJsonObject);
        DescriptionObject->SetStringField(TEXT("type"), TEXT("doc"));
        DescriptionObject->SetNumberField(TEXT("version"), 1);
        
        TArray<TSharedPtr<FJsonValue>> ContentArray;
        TSharedPtr<FJsonObject> ParagraphObject = MakeShareable(new FJsonObject);
        ParagraphObject->SetStringField(TEXT("type"), TEXT("paragraph"));
        
        TArray<TSharedPtr<FJsonValue>> TextArray;
        TSharedPtr<FJsonObject> TextObject = MakeShareable(new FJsonObject);
        TextObject->SetStringField(TEXT("type"), TEXT("text"));
        TextObject->SetStringField(TEXT("text"), Description);
        TextArray.Add(MakeShareable(new FJsonValueObject(TextObject)));
        
        ParagraphObject->SetArrayField(TEXT("content"), TextArray);
        ContentArray.Add(MakeShareable(new FJsonValueObject(ParagraphObject)));
        DescriptionObject->SetArrayField(TEXT("content"), ContentArray);
        
        FieldsObject->SetObjectField(TEXT("description"), DescriptionObject);
    }
    
    // Issue Type
    TSharedPtr<FJsonObject> IssueTypeObject = MakeShareable(new FJsonObject);
    IssueTypeObject->SetStringField(TEXT("name"), IssueType);
    FieldsObject->SetObjectField(TEXT("issuetype"), IssueTypeObject);
    
    // Project
    TSharedPtr<FJsonObject> ProjectObject = MakeShareable(new FJsonObject);
    ProjectObject->SetStringField(TEXT("key"), ProjectKey);
    FieldsObject->SetObjectField(TEXT("project"), ProjectObject);
    
    // Assignee - assign to current user
    TSharedPtr<FJsonObject> AssigneeObject = MakeShareable(new FJsonObject);
    AssigneeObject->SetStringField(TEXT("emailAddress"), ConnectedEmail);
    FieldsObject->SetObjectField(TEXT("assignee"), AssigneeObject);
    
    JsonObject->SetObjectField(TEXT("fields"), FieldsObject);
    
    FString JsonString;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
    FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
    HttpRequest->SetContentAsString(JsonString);
    
    UE_LOG(LogTemp, Warning, TEXT("Creating task with JSON: %s"), *JsonString);
    
    HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
    {
        if (bWasSuccessful && Response.IsValid())
        {
            int32 ResponseCode = Response->GetResponseCode();
            UE_LOG(LogTemp, Warning, TEXT("Create task response code: %d"), ResponseCode);
            UE_LOG(LogTemp, Warning, TEXT("Create task response body: %s"), *Response->GetContentAsString());
            
            if (ResponseCode == 201 || ResponseCode == 200)
            {
                OnComplete.ExecuteIfBound(true, Response->GetContentAsString());
            }
            else
            {
                OnComplete.ExecuteIfBound(false, Response->GetContentAsString());
            }
        }
        else
        {
            OnComplete.ExecuteIfBound(false, TEXT("Network error"));
        }
    });
    
    HttpRequest->ProcessRequest();
}

