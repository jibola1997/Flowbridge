#include "JiraTaskManager.h"
#include "JiraApiClient.h"
#include "TimeTrackingManager.h"
#include "SlateBasics.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSpacer.h"
#include "Framework/Application/SlateApplication.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"

#define LOCTEXT_NAMESPACE "FTestPluginModule"
FJiraTask FJiraTask::FromJson(TSharedPtr<FJsonObject> IssueObject)
{
    FJiraTask Task;
    
    if (!IssueObject.IsValid())
    {
        return Task;
    }
    
    Task.IssueKey = IssueObject->GetStringField(TEXT("key"));
    
    TSharedPtr<FJsonObject> FieldsObject = IssueObject->GetObjectField(TEXT("fields"));
    if (FieldsObject.IsValid())
    {
        Task.Summary = FieldsObject->GetStringField(TEXT("summary"));
        
        // Get status
        TSharedPtr<FJsonObject> StatusObject = FieldsObject->GetObjectField(TEXT("status"));
        if (StatusObject.IsValid())
        {
            Task.StatusName = StatusObject->GetStringField(TEXT("name"));
        }
        
        // Get issue type
        TSharedPtr<FJsonObject> IssueTypeObject = FieldsObject->GetObjectField(TEXT("issuetype"));
        if (IssueTypeObject.IsValid())
        {
            Task.IssueTypeName = IssueTypeObject->GetStringField(TEXT("name"));
        }
        
        // Get priority
        TSharedPtr<FJsonObject> PriorityObject = FieldsObject->GetObjectField(TEXT("priority"));
        if (PriorityObject.IsValid())
        {
            Task.PriorityName = PriorityObject->GetStringField(TEXT("name"));
        }
        else
        {
            Task.PriorityName = TEXT("None");
        }
        
        // Get assignee
        TSharedPtr<FJsonObject> AssigneeObject = FieldsObject->GetObjectField(TEXT("assignee"));
        if (AssigneeObject.IsValid())
        {
            Task.AssigneeName = AssigneeObject->GetStringField(TEXT("displayName"));
        }
    }
    
    return Task;
}

FJiraTaskManager::FJiraTaskManager(TSharedPtr<FJiraApiClient> InApiClient, TSharedPtr<FTimeTrackingManager> InTimeManager)
    : ApiClient(InApiClient)
    , TimeManager(InTimeManager)
{
}

FJiraTaskManager::~FJiraTaskManager()
{
}

void FJiraTaskManager::LoadCurrentSprintTasks(FOnTasksLoaded OnLoaded)
{
    // Clear transition options to prevent stale pointers
    TaskTransitionOptions.Empty();
    
    if (!ApiClient.IsValid())
    {
        OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        return;
    }
    
    ApiClient->GetCurrentSprintTasks(FOnJiraRequestComplete::CreateLambda([this, OnLoaded](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            UE_LOG(LogTemp, Warning, TEXT("Raw JSON Response: %s"), *Response);
            
            // Parse JSON response and extract task objects
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                UE_LOG(LogTemp, Warning, TEXT("JSON parsed successfully"));
                
                const TArray<TSharedPtr<FJsonValue>>* IssuesArray;
                if (JsonObject->TryGetArrayField(TEXT("issues"), IssuesArray))
                {
                    UE_LOG(LogTemp, Warning, TEXT("Found issues array with %d items"), IssuesArray->Num());
                    
                    TArray<TSharedPtr<FJsonObject>> TaskObjects;
                    for (const TSharedPtr<FJsonValue>& IssueValue : *IssuesArray)
                    {
                        TSharedPtr<FJsonObject> IssueObject = IssueValue->AsObject();
                        if (IssueObject.IsValid())
                        {
                            TaskObjects.Add(IssueObject);
                            
                            // Log the first task for debugging
                            if (TaskObjects.Num() == 1)
                            {
                                FString IssueKey = IssueObject->GetStringField(TEXT("key"));
                                UE_LOG(LogTemp, Warning, TEXT("First task key: %s"), *IssueKey);
                            }
                        }
                    }
                    
                    UE_LOG(LogTemp, Warning, TEXT("Loaded %d current sprint tasks"), TaskObjects.Num());
                    OnLoaded.ExecuteIfBound(TaskObjects);
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("No 'issues' field found in response"));
                    
                    // Log all available fields
                    for (auto& Field : JsonObject->Values)
                    {
                        UE_LOG(LogTemp, Warning, TEXT("Available field: %s"), *Field.Key);
                    }
                    
                    OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
                }
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to parse JSON response: %s"), *Response);
                OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to load current sprint tasks: %s"), *Response);
            OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        }
    }));
}

void FJiraTaskManager::LoadBacklogTasks(FOnTasksLoaded OnLoaded)
{
    // Clear transition options to prevent stale pointers
    TaskTransitionOptions.Empty();
    
    if (!ApiClient.IsValid())
    {
        OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        return;
    }
    
    ApiClient->GetBacklogTasks(FOnJiraRequestComplete::CreateLambda([this, OnLoaded](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            // Parse JSON response and extract task objects
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                const TArray<TSharedPtr<FJsonValue>>* IssuesArray;
                if (JsonObject->TryGetArrayField(TEXT("issues"), IssuesArray))
                {
                    TArray<TSharedPtr<FJsonObject>> TaskObjects;
                    for (const TSharedPtr<FJsonValue>& IssueValue : *IssuesArray)
                    {
                        TSharedPtr<FJsonObject> IssueObject = IssueValue->AsObject();
                        if (IssueObject.IsValid())
                        {
                            TaskObjects.Add(IssueObject);
                        }
                    }
                    
                    UE_LOG(LogTemp, Warning, TEXT("Loaded %d backlog tasks"), TaskObjects.Num());
                    OnLoaded.ExecuteIfBound(TaskObjects);
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("No 'issues' field found in backlog response"));
                    OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
                }
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to parse backlog JSON response"));
                OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to load backlog tasks: %s"), *Response);
            OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        }
    }));
}

void FJiraTaskManager::LoadCompletedTasks(FOnTasksLoaded OnLoaded)
{
    // Clear transition options to prevent stale pointers
    TaskTransitionOptions.Empty();
    
    if (!ApiClient.IsValid())
    {
        OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        return;
    }
    
    ApiClient->GetCompletedTasks(FOnJiraRequestComplete::CreateLambda([this, OnLoaded](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            // Parse JSON response and extract task objects
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                const TArray<TSharedPtr<FJsonValue>>* IssuesArray;
                if (JsonObject->TryGetArrayField(TEXT("issues"), IssuesArray))
                {
                    TArray<TSharedPtr<FJsonObject>> TaskObjects;
                    for (const TSharedPtr<FJsonValue>& IssueValue : *IssuesArray)
                    {
                        TSharedPtr<FJsonObject> IssueObject = IssueValue->AsObject();
                        if (IssueObject.IsValid())
                        {
                            TaskObjects.Add(IssueObject);
                        }
                    }
                    
                    UE_LOG(LogTemp, Warning, TEXT("Loaded %d completed tasks"), TaskObjects.Num());
                    OnLoaded.ExecuteIfBound(TaskObjects);
                }
                else
                {
                    UE_LOG(LogTemp, Warning, TEXT("No 'issues' field found in completed response"));
                    OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
                }
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("Failed to parse completed JSON response"));
                OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to load completed tasks: %s"), *Response);
            OnLoaded.ExecuteIfBound(TArray<TSharedPtr<FJsonObject>>());
        }
    }));
}

void FJiraTaskManager::RefreshAllTasks()
{
    // This would typically refresh all currently loaded task lists
    // Implementation depends on how you want to handle multiple simultaneous loads
}

void FJiraTaskManager::TransitionTask(const FString& IssueKey, const FString& TransitionId, const FString& TransitionName)
{
    if (!ApiClient.IsValid())
    {
        return;
    }
    
    UE_LOG(LogTemp, Warning, TEXT("Performing transition: %s -> %s (ID: %s)"), *IssueKey, *TransitionName, *TransitionId);
    
    // Handle time tracking based on transition
    if (TimeManager.IsValid() && TimeManager->IsAutoTimeTrackingEnabled())
    {
        // Smart detection of "start work" transitions
        if (TransitionName.Contains(TEXT("Progress")) || 
            TransitionName.Contains(TEXT("Start")) || 
            TransitionName.Contains(TEXT("Doing")))
        {
            TimeManager->StartTracking(IssueKey);
        }
        // Smart detection of "finish work" transitions  
        else if (TransitionName.Contains(TEXT("Done")) || 
                 TransitionName.Contains(TEXT("Complete")) || 
                 TransitionName.Contains(TEXT("Resolve")) ||
                 TransitionName.Contains(TEXT("Close")))
        {
            TimeManager->StopTracking(IssueKey);
        }
    }
    
    ApiClient->TransitionTask(IssueKey, TransitionId, FOnJiraRequestComplete::CreateLambda([this, IssueKey, TransitionName](bool bSuccess, const FString& Response)
    {
        HandleTransitionResponse(IssueKey, TransitionName, bSuccess, Response);
    }));
}

void FJiraTaskManager::MarkTaskAsComplete(const FString& IssueKey)
{
    if (!ApiClient.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot mark task complete - API client not available"));
        return;
    }
    
    UE_LOG(LogTemp, Warning, TEXT("Marking task %s as complete..."), *IssueKey);
    
    // Get available transitions to find the "Close" transition
    ApiClient->GetTaskTransitions(IssueKey, FOnJiraRequestComplete::CreateLambda([this, IssueKey](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            TArray<TSharedPtr<FJiraTransition>> Transitions = ParseTransitionsFromResponse(Response);
            
            FString CloseTransitionId;
            for (const auto& Transition : Transitions)
            {
                if (Transition->TransitionName.Contains(TEXT("Close")) || Transition->TransitionName.Contains(TEXT("close")))
                {
                    CloseTransitionId = Transition->TransitionId;
                    UE_LOG(LogTemp, Warning, TEXT("Found Close transition for %s: %s"), *IssueKey, *Transition->TransitionName);
                    break;
                }
            }
            
            if (!CloseTransitionId.IsEmpty())
            {
                // Stop time tracking and log work if needed
                if (TimeManager.IsValid())
                {
                    TimeManager->StopTracking(IssueKey);
                    
                    double TotalTime = TimeManager->GetTotalElapsedTime(IssueKey);
                    if (TotalTime > TimeManager->GetMinimumLogTime())
                    {
                        FString TimeSpent = FTimeTrackingManager::FormatSecondsToJiraTime(TotalTime);
                        ApiClient->LogWorkToTask(IssueKey, TimeSpent, FOnJiraRequestComplete::CreateLambda([IssueKey](bool bLogSuccess, const FString& LogResponse)
                        {
                            if (bLogSuccess)
                            {
                                UE_LOG(LogTemp, Warning, TEXT("Work logged for %s"), *IssueKey);
                            }
                            else
                            {
                                UE_LOG(LogTemp, Error, TEXT("Failed to log work for %s: %s"), *IssueKey, *LogResponse);
                            }
                        }));
                    }
                }
                
                // Execute the close transition
                TransitionTask(IssueKey, CloseTransitionId, TEXT("Close"));
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("No 'Close' transition found for %s"), *IssueKey);
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to get transitions for %s"), *IssueKey);
        }
    }));
}

void FJiraTaskManager::FetchTransitionsForTask(const FString& IssueKey)
{
    if (!ApiClient.IsValid())
    {
        return;
    }
    
    ApiClient->GetTaskTransitions(IssueKey, FOnJiraRequestComplete::CreateLambda([this, IssueKey](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            TArray<TSharedPtr<FJiraTransition>> Transitions = ParseTransitionsFromResponse(Response);
            TaskTransitionOptions.Add(IssueKey, Transitions);
            
            // Update current options if this is the same task
            CurrentTransitionOptions = Transitions;
            
            UE_LOG(LogTemp, Warning, TEXT("Loaded %d transitions for %s"), Transitions.Num(), *IssueKey);
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to fetch transitions for %s"), *IssueKey);
        }
    }));
}

void FJiraTaskManager::SetTaskEstimate(const FString& IssueKey, const FString& EstimateString)
{
    if (!TimeManager.IsValid())
    {
        return;
    }
    
    // Validate the estimate format
    int32 Seconds = FTimeTrackingManager::ParseEstimateToSeconds(EstimateString);
    if (Seconds <= 0)
    {
        UE_LOG(LogTemp, Error, TEXT("Invalid estimate format: %s"), *EstimateString);
        return;
    }
    
    // Store locally first
    TimeManager->SetOriginalEstimate(IssueKey, EstimateString);
    
    UE_LOG(LogTemp, Warning, TEXT("Setting original estimate for %s: %s (%d seconds)"), *IssueKey, *EstimateString, Seconds);
    
    // Send to Jira
    if (ApiClient.IsValid())
    {
        ApiClient->UpdateTaskEstimate(IssueKey, EstimateString, FOnJiraRequestComplete::CreateLambda([this, IssueKey, EstimateString](bool bSuccess, const FString& Response)
        {
            HandleEstimateResponse(IssueKey, EstimateString, bSuccess, Response);
        }));
    }
}

void FJiraTaskManager::ReestimateTask(const FString& IssueKey, const FString& NewEstimateString)
{
    if (!TimeManager.IsValid())
    {
        return;
    }
    
    // Perform re-estimation through time manager
    TimeManager->PerformReestimate(IssueKey, NewEstimateString);
    
    // Send to Jira
    if (ApiClient.IsValid())
    {
        ApiClient->UpdateTaskReestimate(IssueKey, NewEstimateString, FOnJiraRequestComplete::CreateLambda([this, IssueKey, NewEstimateString](bool bSuccess, const FString& Response)
        {
            if (bSuccess)
            {
                UE_LOG(LogTemp, Warning, TEXT("Successfully updated originalEstimate for %s to %s"), *IssueKey, *NewEstimateString);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("Jira rejected originalEstimate update for %s (using local tracking)"), *IssueKey);
            }
        }));
    }
}

TSharedRef<SWidget> FJiraTaskManager::CreateTaskWidget(const FJiraTask& Task)
{
    return SNew(SBorder)
        .BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
        .Padding(10, 8)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot()
            .AutoHeight()
            [
                CreateTaskInfoRow(Task)
            ]
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0, 5, 0, 0)
            [
                CreateTaskActionsRow(Task)
            ]
        ];
}

TSharedRef<SWidget> FJiraTaskManager::CreateEstimateWidget(const FString& IssueKey)
{
    if (!TimeManager.IsValid())
    {
        return SNew(STextBlock).Text(FText::FromString(TEXT("No Time Manager")));
    }
    
    bool bHasEstimate = TimeManager->HasEstimate(IssueKey);
    
    if (!bHasEstimate)
    {
        // No estimate set - show "Set Estimate" button
        return SNew(SButton)
            .Text(FText::FromString(TEXT("Set Estimate")))
            .ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
            .OnClicked_Lambda([this, IssueKey]() -> FReply {
                // Trigger estimate dialog
                if (OnTaskAction.IsBound())
                {
                    OnTaskAction.ExecuteIfBound(IssueKey, TEXT("ShowEstimateDialog"));
                }
                return FReply::Handled();
            })
            .ToolTipText(FText::FromString(TEXT("Click to set original estimate for this task")));
    }
    else
    {
        // Has estimate - show locked estimate with reestimate option
        FString CurrentEstimate = TimeManager->GetEstimate(IssueKey);
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot()
            .AutoWidth()
            [
                SNew(STextBlock)
                .Text(FText::FromString(FString::Printf(TEXT("Est: %s"), *CurrentEstimate)))
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
                .ColorAndOpacity(FLinearColor(0.7f, 0.9f, 0.7f, 1.0f)) // Soft green to show it's locked
            ]
            + SHorizontalBox::Slot()
            .AutoWidth()
            .Padding(5, 0, 0, 0)
            [
                SNew(SButton)
                .Text(FText::FromString(TEXT("↻")))
                .ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton"))
                .OnClicked_Lambda([this, IssueKey]() -> FReply {
                    if (OnTaskAction.IsBound())
                    {
                        OnTaskAction.ExecuteIfBound(IssueKey, TEXT("ShowReestimateDialog"));
                    }
                    return FReply::Handled();
                })
                .ToolTipText(FText::FromString(TEXT("Re-estimate this task (preserves logged time)")))
            ];
    }
}

TSharedRef<SWidget> FJiraTaskManager::CreateTransitionDropdown(const FString& IssueKey, const FString& CurrentStatus)
{
   // Check if this is a completed task first
    bool bIsCompletedTask = CurrentStatus.Contains(TEXT("Done")) || 
                           CurrentStatus.Contains(TEXT("Closed")) || 
                           CurrentStatus.Contains(TEXT("Resolved"));
    
    if (bIsCompletedTask)
    {
        return SNew(SButton)
            .Text(LOCTEXT("ReopenTaskButton", "Reopen"))
            .ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
            .OnClicked_Lambda([this, IssueKey]() -> FReply {
                ReopenCompletedTask(IssueKey);
                return FReply::Handled();
            })
            .ToolTipText(LOCTEXT("ReopenTaskTooltip", "Reopen this completed task"));
    }
    else
    {
        // Copy transitions to stable member variable
        if (TaskTransitionOptions.Contains(IssueKey))
        {
            CurrentTransitionOptions = TaskTransitionOptions[IssueKey];
        }
        else
        {
            CurrentTransitionOptions.Empty();
            FetchTransitionsForTask(IssueKey);
        }
        
        return SNew(SComboBox<TSharedPtr<FJiraTransition>>)
            .OptionsSource(&CurrentTransitionOptions)  // Use stable member variable
            .OnGenerateWidget_Lambda([](TSharedPtr<FJiraTransition> Option) -> TSharedRef<SWidget>
            {
                if (Option.IsValid())
                {
                    return SNew(STextBlock)
                        .Text(FText::FromString(Option->TransitionName))
                        .Margin(FMargin(4, 2));
                }
                return SNew(STextBlock).Text(FText::FromString(TEXT("Loading...")));
            })
            .OnSelectionChanged_Lambda([this, IssueKey](TSharedPtr<FJiraTransition> Selected, ESelectInfo::Type SelectType)
            {
                if (Selected.IsValid() && SelectType != ESelectInfo::OnNavigation)
                {
                    TransitionTask(IssueKey, Selected->TransitionId, Selected->TransitionName);
                }
            })
            .Content()
            [
                SNew(STextBlock)
                .Text(FText::FromString(CurrentStatus))
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
                .ColorAndOpacity(GetStatusColor(CurrentStatus))
            ];
    }
}

void FJiraTaskManager::SortTasksByPriority(TArray<FJiraTask>& Tasks)
{
    Tasks.Sort([](const FJiraTask& A, const FJiraTask& B) -> bool
    {
        // Simple priority sorting - you might want to make this more sophisticated
        auto GetPriorityValue = [](const FString& Priority) -> int32
        {
            if (Priority.Contains(TEXT("Highest")) || Priority.Contains(TEXT("CP1"))) return 1;
            if (Priority.Contains(TEXT("High")) || Priority.Contains(TEXT("CP2"))) return 2;
            if (Priority.Contains(TEXT("Medium")) || Priority.Contains(TEXT("CP3"))) return 3;
            if (Priority.Contains(TEXT("Low")) || Priority.Contains(TEXT("CP4"))) return 4;
            return 999; // Unknown priority goes to end
        };
        
        return GetPriorityValue(A.PriorityName) < GetPriorityValue(B.PriorityName);
    });
}

TArray<FJiraTask> FJiraTaskManager::FilterTasksByStatus(const TArray<FJiraTask>& Tasks, const TArray<FString>& StatusFilters)
{
    TArray<FJiraTask> FilteredTasks;
    
    for (const FJiraTask& Task : Tasks)
    {
        for (const FString& Status : StatusFilters)
        {
            if (Task.StatusName.Contains(Status))
            {
                FilteredTasks.Add(Task);
                break;
            }
        }
    }
    
    return FilteredTasks;
}

FLinearColor FJiraTaskManager::GetStatusColor(const FString& StatusName)
{
    if (StatusName.Contains(TEXT("Progress")) || StatusName.Contains(TEXT("Doing")))
    {
        return FLinearColor::Yellow;
    }
    else if (StatusName.Contains(TEXT("Done")) || StatusName.Contains(TEXT("Resolved")))
    {
        return FLinearColor::Green;
    }
    else if (StatusName.Contains(TEXT("To Do")) || StatusName.Contains(TEXT("Open")))
    {
        return FLinearColor::White;
    }
    else
    {
        return FLinearColor::Gray;
    }
}

FLinearColor FJiraTaskManager::GetPriorityColor(const FString& PriorityName)
{
    // Handle both standard Jira and CP system
    if (PriorityName.Contains(TEXT("Highest")) || PriorityName.Contains(TEXT("CP1")))
    {
        return FLinearColor::Red;
    }
    else if (PriorityName.Contains(TEXT("High")) || PriorityName.Contains(TEXT("CP2")) || PriorityName.Contains(TEXT("CP3")))
    {
        return FLinearColor(1.0f, 0.5f, 0.0f); // Orange
    }
    else if (PriorityName.Contains(TEXT("Medium")) || PriorityName.Contains(TEXT("CP4")) || PriorityName.Contains(TEXT("CP5")))
    {
        return FLinearColor::Yellow;
    }
    else if (PriorityName.Contains(TEXT("Low")) || PriorityName.Contains(TEXT("CP6")) || PriorityName.Contains(TEXT("CP7")) || PriorityName.Contains(TEXT("CP8")))
    {
        return FLinearColor::Green;
    }
    else
    {
        return FLinearColor::White;
    }
}

// Private helper methods

TArray<FJiraTask> FJiraTaskManager::ParseTasksFromResponse(const FString& ResponseBody)
{
    TArray<FJiraTask> Tasks;
    
    TSharedPtr<FJsonObject> JsonObject;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
    
    if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
    {
        const TArray<TSharedPtr<FJsonValue>>* IssuesArray;
        if (JsonObject->TryGetArrayField(TEXT("issues"), IssuesArray))
        {
            for (const TSharedPtr<FJsonValue>& IssueValue : *IssuesArray)
            {
                TSharedPtr<FJsonObject> IssueObject = IssueValue->AsObject();
                if (IssueObject.IsValid())
                {
                    FJiraTask Task = FJiraTask::FromJson(IssueObject);
                    if (Task.IsValid())
                    {
                        Tasks.Add(Task);
                    }
                }
            }
        }
    }
    
    return Tasks;
}

TArray<TSharedPtr<FJiraTransition>> FJiraTaskManager::ParseTransitionsFromResponse(const FString& ResponseBody)
{
    TArray<TSharedPtr<FJiraTransition>> Transitions;
    
    TSharedPtr<FJsonObject> JsonObject;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ResponseBody);
    
    if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
    {
        const TArray<TSharedPtr<FJsonValue>>* TransitionsArray;
        if (JsonObject->TryGetArrayField(TEXT("transitions"), TransitionsArray))
        {
            for (const TSharedPtr<FJsonValue>& TransitionValue : *TransitionsArray)
            {
                TSharedPtr<FJsonObject> TransitionObject = TransitionValue->AsObject();
                if (TransitionObject.IsValid())
                {
                    FString TransitionId = TransitionObject->GetStringField(TEXT("id"));
                    FString TransitionName = TransitionObject->GetStringField(TEXT("name"));
                    
                    Transitions.Add(MakeShared<FJiraTransition>(TransitionId, TransitionName));
                }
            }
        }
    }
    
    return Transitions;
}

void FJiraTaskManager::HandleTransitionResponse(const FString& IssueKey, const FString& TransitionName, bool bSuccess, const FString& Response)
{
    if (bSuccess)
    {
        UE_LOG(LogTemp, Warning, TEXT("Successfully transitioned %s to %s"), *IssueKey, *TransitionName);
        
        if (OnTaskAction.IsBound())
        {
            OnTaskAction.ExecuteIfBound(IssueKey, TEXT("RefreshTasks"));
        }
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("Transition failed for %s: %s"), *IssueKey, *Response);
    }
}

void FJiraTaskManager::HandleEstimateResponse(const FString& IssueKey, const FString& EstimateString, bool bSuccess, const FString& Response)
{
    if (bSuccess)
    {
        UE_LOG(LogTemp, Warning, TEXT("Successfully set estimate for %s: %s"), *IssueKey, *EstimateString);
    }
    else
    {
        UE_LOG(LogTemp, Error, TEXT("Failed to set estimate for %s: %s"), *IssueKey, *Response);
    }
    
    if (OnTaskAction.IsBound())
    {
        OnTaskAction.ExecuteIfBound(IssueKey, TEXT("RefreshTasks"));
    }
}

TSharedRef<SWidget> FJiraTaskManager::CreateTaskInfoRow(const FJiraTask& Task)
{
    return SNew(SHorizontalBox)
        // Issue key
        + SHorizontalBox::Slot()
        .AutoWidth()
        .Padding(0, 0, 10, 0)
        [
            SNew(STextBlock)
            .Text(FText::FromString(Task.IssueKey))
            .Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
            .ColorAndOpacity(FLinearColor::Blue)
        ]
        // Summary
        + SHorizontalBox::Slot()
        .FillWidth(1.0f)
        [
            SNew(STextBlock)
            .Text(FText::FromString(Task.Summary))
            .AutoWrapText(true)
        ];
}

TSharedRef<SWidget> FJiraTaskManager::CreateTaskActionsRow(const FJiraTask& Task)
{
    return SNew(SHorizontalBox)
        // Issue type
        + SHorizontalBox::Slot()
        .AutoWidth()
        .Padding(0, 0, 15, 0)
        [
            SNew(STextBlock)
            .Text(FText::FromString(FString::Printf(TEXT("Type: %s"), *Task.IssueTypeName)))
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
            .ColorAndOpacity(FLinearColor::Gray)
        ]
        // Priority
        + SHorizontalBox::Slot()
        .AutoWidth()
        .Padding(0, 0, 15, 0)
        [
            SNew(STextBlock)
            .Text(FText::FromString(FString::Printf(TEXT("Priority: %s"), *Task.PriorityName)))
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
            .ColorAndOpacity(GetPriorityColor(Task.PriorityName))
        ]
        // Status
        + SHorizontalBox::Slot()
        .AutoWidth()
        [
            SNew(STextBlock)
            .Text(FText::FromString(FString::Printf(TEXT("Status: %s"), *Task.StatusName)))
            .Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
            .ColorAndOpacity(GetStatusColor(Task.StatusName))
        ]
        // Spacer
        + SHorizontalBox::Slot()
        .FillWidth(1.0f)
        [
            SNew(SSpacer)
        ]
        // Estimate section
        + SHorizontalBox::Slot()
        .AutoWidth()
        .Padding(0, 0, 15, 0)
        [
            CreateEstimateWidget(Task.IssueKey)
        ]
        // Action dropdown
        + SHorizontalBox::Slot()
        .AutoWidth()
        [
            CreateTransitionDropdown(Task.IssueKey, Task.StatusName)
        ];
}

void FJiraTaskManager::ReopenCompletedTask(const FString& IssueKey)
{
   if (!ApiClient.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot reopen task - API client not available"));
        return;
    }
    
    UE_LOG(LogTemp, Warning, TEXT("Reopening task %s..."), *IssueKey);
    
    // Get available transitions to find the "Reopen" transition
    ApiClient->GetTaskTransitions(IssueKey, FOnJiraRequestComplete::CreateLambda([this, IssueKey](bool bSuccess, const FString& Response)
    {
        if (bSuccess)
        {
            TArray<TSharedPtr<FJiraTransition>> Transitions = ParseTransitionsFromResponse(Response);
            
            FString ReopenTransitionId;
            FString ReopenTransitionName;
            
            // Look for common reopen transition names
            for (const auto& Transition : Transitions)
            {
                FString TransitionName = Transition->TransitionName.ToLower();
                if (TransitionName.Contains(TEXT("Reopened")) || 
                    TransitionName.Contains(TEXT("to do")) ||
                    TransitionName.Contains(TEXT("open")) ||
                    TransitionName.Contains(TEXT("progress")) ||
                    TransitionName.Contains(TEXT("backlog")))
                {
                    ReopenTransitionId = Transition->TransitionId;
                    ReopenTransitionName = Transition->TransitionName;
                    UE_LOG(LogTemp, Warning, TEXT("Found reopen transition for %s: %s (ID: %s)"), 
                        *IssueKey, *ReopenTransitionName, *ReopenTransitionId);
                    break;
                }
            }
            
            if (!ReopenTransitionId.IsEmpty())
            {
                // Execute the reopen transition
                TransitionTask(IssueKey, ReopenTransitionId, ReopenTransitionName);
            }
            else
            {
                UE_LOG(LogTemp, Error, TEXT("No suitable reopen transition found for %s"), *IssueKey);
                
                // Debug: Log all available transitions
                UE_LOG(LogTemp, Warning, TEXT("Available transitions for %s:"), *IssueKey);
                for (const auto& Transition : Transitions)
                {
                    UE_LOG(LogTemp, Warning, TEXT("  - %s (ID: %s)"), *Transition->TransitionName, *Transition->TransitionId);
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to get transitions for reopen: %s"), *IssueKey);
        }
    }));
}