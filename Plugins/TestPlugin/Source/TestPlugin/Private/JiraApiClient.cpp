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
    FString JQL = TEXT("assignee = currentUser() AND sprint in openSprints() AND status NOT IN ('Resolved', 'Closed', 'Done') ORDER BY status ASC, updated DESC");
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

void FJiraApiClient::GetBacklogTasks(FOnJiraRequestComplete OnComplete)
{
    if (!bIsConnected)
    {
        OnComplete.ExecuteIfBound(false, TEXT("Not connected"));
        return;
    }
    
    // Original working JQL for backlog tasks (not in any sprint)
    FString JQL = TEXT("assignee = currentUser() AND resolution = Unresolved AND (sprint is null OR sprint is EMPTY) AND status NOT IN ('Resolved', 'Closed', 'Done') ORDER BY updated DESC");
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
    FString JQL = TEXT("assignee = currentUser() AND (status IN ('Resolved', 'Closed', 'Done') OR resolution IS NOT EMPTY) ORDER BY updated DESC");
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