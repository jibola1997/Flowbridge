

#include "NotificationManager.h"
#include "Framework/Notifications/NotificationManager.h"

#include "Styling/AppStyle.h"
#include "Widgets/Notifications/SNotificationList.h"

FPMNotificationManager::FPMNotificationManager()
    : PollingIntervalSeconds(30.0f)
    , bNotificationsEnabled(true)
{
    // Initialize notification type settings - both enabled by default
    NotificationTypeSettings.Add(EPMNotificationType::TaskAssigned, true);
    NotificationTypeSettings.Add(EPMNotificationType::CommentAdded, true);
    
    UE_LOG(LogTemp, Warning, TEXT("PMFPMNotificationManager initialized"));
}

FPMNotificationManager::~FPMNotificationManager()
{
    StopPolling();
}

void FPMNotificationManager::StartPolling()
{
    UE_LOG(LogTemp, Warning, TEXT("DEBUG: StartPolling called - Enabled: %s, Tasks: %d"), 
         bNotificationsEnabled ? TEXT("YES") : TEXT("NO"), TrackedTasks.Num());
        
    if (!bNotificationsEnabled || TrackedTasks.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Cannot start polling - notifications disabled or no tracked tasks"));
        return;
    }
    
    UWorld* World = GetWorld();
    if (!World)
    {
        UE_LOG(LogTemp, Error, TEXT("DEBUG: Cannot start polling - no world context"));
        return;
    }
    
    // Stop existing timer if running
    if (PollingTimerHandle.IsValid())
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Stopping existing timer"));
        World->GetTimerManager().ClearTimer(PollingTimerHandle);
    }
    
    // Start new timer
    World->GetTimerManager().SetTimer(
        PollingTimerHandle,
        FTimerDelegate::CreateRaw(this, &FPMNotificationManager::CheckForUpdates),
        PollingIntervalSeconds,
        true // Loop
    );
    
    UE_LOG(LogTemp, Warning, TEXT("DEBUG: Started PM notification polling (%.1f second intervals, %d tracked tasks)"), 
        PollingIntervalSeconds, TrackedTasks.Num());
}

void FPMNotificationManager::StopPolling()
{
    UWorld* World = GetWorld();
    if (World && PollingTimerHandle.IsValid())
    {
        World->GetTimerManager().ClearTimer(PollingTimerHandle);
        UE_LOG(LogTemp, Warning, TEXT("Stopped PM notification polling"));
    }
    
    PollingTimerHandle.Invalidate();
}

void FPMNotificationManager::SetPollingInterval(float IntervalSeconds)
{
    PollingIntervalSeconds = IntervalSeconds;
    
    // Restart polling with new interval if currently running
    if (PollingTimerHandle.IsValid())
    {
        StopPolling();
        StartPolling();
    }
}

void FPMNotificationManager::AddTrackedTask(const FString& TaskId)
{
    UE_LOG(LogTemp, Warning, TEXT("DEBUG: AddTrackedTask called for %s"), *TaskId);
    
    if (!TrackedTasks.Contains(TaskId))
    {
        TrackedTasks.Add(TaskId, FTrackedTaskInfo(TaskId));
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Added task %s to PM notification tracking (total: %d)"), *TaskId, TrackedTasks.Num());
        
        // Start polling if this is the first task
        if (TrackedTasks.Num() == 1)
        {
            UE_LOG(LogTemp, Warning, TEXT("DEBUG: First task added, starting polling"));
            StartPolling();
        }
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Task %s already tracked"), *TaskId);
    }
}

void FPMNotificationManager::RemoveTrackedTask(const FString& TaskId)
{
    if (TrackedTasks.Remove(TaskId) > 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("Removed task %s from PM notification tracking"), *TaskId);
        
        // Stop polling if no tasks left
        if (TrackedTasks.Num() == 0)
        {
            StopPolling();
        }
    }
}

void FPMNotificationManager::ClearAllTrackedTasks()
{
    int32 RemovedCount = TrackedTasks.Num();
    TrackedTasks.Empty();
    StopPolling();
    
    UE_LOG(LogTemp, Warning, TEXT("Cleared all %d tracked tasks from PM notifications"), RemovedCount);
}

void FPMNotificationManager::SetNotificationsEnabled(bool bEnabled)
{
    bNotificationsEnabled = bEnabled;
    
    if (bEnabled && TrackedTasks.Num() > 0)
    {
        StartPolling();
    }
    else
    {
        StopPolling();
    }
    
    UE_LOG(LogTemp, Warning, TEXT("PM notifications %s"), bEnabled ? TEXT("enabled") : TEXT("disabled"));
}

void FPMNotificationManager::SetNotificationTypeEnabled(EPMNotificationType NotificationType, bool bEnabled)
{
    NotificationTypeSettings.Add(NotificationType, bEnabled);
    
    FString TypeName = (NotificationType == EPMNotificationType::TaskAssigned) ? TEXT("TaskAssigned") : TEXT("CommentAdded");
    UE_LOG(LogTemp, Warning, TEXT("PM notification type %s %s"), *TypeName, bEnabled ? TEXT("enabled") : TEXT("disabled"));
}

bool FPMNotificationManager::IsNotificationTypeEnabled(EPMNotificationType NotificationType) const
{
    const bool* Setting = NotificationTypeSettings.Find(NotificationType);
    return Setting ? *Setting : false;
}

void FPMNotificationManager::SetTaskAndCommentCheckCallback(TFunction<void(const FString&, TFunction<void(bool, const FString&, const FString&, const TArray<FString>&, const FString&, const FString&)>)> Callback)
{
    TaskAndCommentCheckCallback = Callback;
    UE_LOG(LogTemp, Warning, TEXT("PM notification combined task+comment check callback set"));
}

void FPMNotificationManager::CheckTaskData(const FString& TaskId)
{
    // Single callback that gets all data at once
    TaskAndCommentCheckCallback(TaskId, [this, TaskId](bool bSuccess, const FString& AssigneeEmail, const FString& TaskSummary, const TArray<FString>& CommentIds, const FString& LatestAuthor, const FString& LatestCommentText)
    {
        OnTaskDataChecked(TaskId, bSuccess, AssigneeEmail, TaskSummary, CommentIds, LatestAuthor, LatestCommentText);
    });
}

void FPMNotificationManager::OnTaskDataChecked(const FString& TaskId, bool bSuccess, const FString& AssigneeEmail, const FString& TaskSummary, const TArray<FString>& CommentIds, const FString& LatestAuthor, const FString& LatestCommentText)
{
    if (!bSuccess || !TrackedTasks.Contains(TaskId))
    {
        return;
    }
    
    FTrackedTaskInfo& TaskInfo = TrackedTasks[TaskId];
    
    // Check assignment notifications (if enabled)
    if (IsNotificationTypeEnabled(EPMNotificationType::TaskAssigned))
    {
        bool bIsAssignedToMe = !AssigneeEmail.IsEmpty();
        
        if (TaskInfo.LastChecked == FDateTime::MinValue())
        {
            // First check - just record current state
            TaskInfo.bWasAssignedToMe = bIsAssignedToMe;
        }
        else if (!TaskInfo.bWasAssignedToMe && bIsAssignedToMe)
        {
            // Newly assigned to me!
            ShowNotification(
                FString::Printf(TEXT("Task assigned: %s"), *TaskId),
                TaskSummary.IsEmpty() ? TEXT("You have been assigned a new task") : TaskSummary,
                TaskId,
                FOnNotificationAction::CreateLambda([](const FString& ItemId, const FString& ActionName)
                {
                    UE_LOG(LogTemp, Warning, TEXT("Assignment notification action: %s on %s"), *ActionName, *ItemId);
                })
            );
        }
        TaskInfo.bWasAssignedToMe = bIsAssignedToMe;
    }
    
    // Check comment notifications (if enabled)
    if (IsNotificationTypeEnabled(EPMNotificationType::CommentAdded))
    {
        if (TaskInfo.LastChecked == FDateTime::MinValue())
        {
            // First check - just record current state
            TaskInfo.LastCommentIds = CommentIds;
            TaskInfo.LastCommentCount = CommentIds.Num();
        }
        else if (CommentIds.Num() > TaskInfo.LastCommentCount)
        {
            // New comments!
            int32 NewCommentCount = CommentIds.Num() - TaskInfo.LastCommentCount;
            UE_LOG(LogTemp, Warning, TEXT("Task %s has %d new comments from %s"), *TaskId, NewCommentCount, *LatestAuthor);
            
            FString NotificationTitle = FString::Printf(TEXT("New comment on %s"), *TaskId);
            FString NotificationSubText = FString::Printf(TEXT("%s: %s"), *LatestAuthor, *LatestCommentText);
            
            ShowNotification(
                NotificationTitle,
                NotificationSubText,
                TaskId,
                FOnNotificationAction::CreateLambda([this](const FString& ItemId, const FString& ActionName)
                {
                    UE_LOG(LogTemp, Warning, TEXT("Comment notification action: %s on %s"), *ActionName, *ItemId);
                })
            );
            
            TaskInfo.LastCommentIds = CommentIds;
            TaskInfo.LastCommentCount = CommentIds.Num();
        }
    }
    
    TaskInfo.LastChecked = FDateTime::Now();
}

void FPMNotificationManager::CheckForUpdates()
{
    if (!bNotificationsEnabled)
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Notifications disabled, skipping check"));
        return;
    }

    if (TrackedTasks.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: No tracked tasks, skipping check"));
        return;
    }

    UE_LOG(LogTemp, Warning, TEXT("DEBUG: Checking PM notifications for %d tracked tasks"), TrackedTasks.Num());

    // List all tracked tasks
    for (auto& TaskPair : TrackedTasks)
    {
        UE_LOG(LogTemp, Warning, TEXT("DEBUG: Tracked task: %s"), *TaskPair.Key);
    }

    // Check each tracked task with SINGLE combined call
    for (auto& TaskPair : TrackedTasks)
    {
        FString TaskId = TaskPair.Key;
    
        // Single combined check instead of separate assignment + comment checks
        if (TaskAndCommentCheckCallback)
        {
            UE_LOG(LogTemp, Warning, TEXT("DEBUG: Checking combined data for task %s"), *TaskId);
            CheckTaskData(TaskId);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("DEBUG: TaskAndCommentCheckCallback is null!"));
        }
    }
}

void FPMNotificationManager::OnTaskAssignmentChecked(const FString& TaskId, bool bSuccess, const FString& AssigneeEmail, const FString& TaskSummary)
{
    if (!bSuccess || !TrackedTasks.Contains(TaskId))
    {
        return;
    }
    
    FTrackedTaskInfo& TaskInfo = TrackedTasks[TaskId];
    
    // Check if this is a fresh assignment to me
    // Note: You'll need to provide a way for the PM tool to tell us "my email"
    // For now, we'll assume the PM tool only calls this when assigned to current user
    bool bIsAssignedToMe = !AssigneeEmail.IsEmpty();
    
    // First time checking or newly assigned
    if (TaskInfo.LastChecked == FDateTime::MinValue())
    {
        // First check - just record current state
        TaskInfo.bWasAssignedToMe = bIsAssignedToMe;
    }
    else if (!TaskInfo.bWasAssignedToMe && bIsAssignedToMe)
    {
        // Newly assigned to me!
        UE_LOG(LogTemp, Warning, TEXT("Task %s was freshly assigned to me"), *TaskId);
        
        ShowNotification(
            FString::Printf(TEXT("Task assigned: %s"), *TaskId),
            TaskSummary.IsEmpty() ? TEXT("You have been assigned a new task") : TaskSummary,
            TaskId,
            FOnNotificationAction::CreateLambda([](const FString& ItemId, const FString& ActionName)
            {
                UE_LOG(LogTemp, Warning, TEXT("Assignment notification action: %s on %s"), *ActionName, *ItemId);
            })
        );
    }
    
    // Update tracking info
    TaskInfo.bWasAssignedToMe = bIsAssignedToMe;
    TaskInfo.LastChecked = FDateTime::Now();
}

void FPMNotificationManager::OnTaskCommentsChecked(const FString& TaskId, bool bSuccess, const TArray<FString>& CommentIds, const FString& LatestAuthor, const FString& LatestCommentText)
{
    if (!bSuccess || !TrackedTasks.Contains(TaskId))
    {
        return;
    }
    
    FTrackedTaskInfo& TaskInfo = TrackedTasks[TaskId];
    
    // First time checking
    if (TaskInfo.LastChecked == FDateTime::MinValue())
    {
        // Just record current state
        TaskInfo.LastCommentIds = CommentIds;
        TaskInfo.LastCommentCount = CommentIds.Num();
    }
    else if (CommentIds.Num() > TaskInfo.LastCommentCount)
    {
        // We have new comments!
        int32 NewCommentCount = CommentIds.Num() - TaskInfo.LastCommentCount;
        UE_LOG(LogTemp, Warning, TEXT("Task %s has %d new comments from %s"), *TaskId, NewCommentCount, *LatestAuthor);
        
        // Create richer notification text
        FString NotificationTitle = FString::Printf(TEXT("New comment on %s"), *TaskId);
        FString NotificationSubText = FString::Printf(TEXT("%s: %s"), *LatestAuthor, *LatestCommentText);
        
        ShowNotification(
            NotificationTitle,
            NotificationSubText,
            TaskId,
            FOnNotificationAction::CreateLambda([this](const FString& ItemId, const FString& ActionName)
            {
                UE_LOG(LogTemp, Warning, TEXT("Comment notification action: %s on %s"), *ActionName, *ItemId);
                // The action will be handled by the TestPlugin callback
            })
        );
        
        // Update tracking info
        TaskInfo.LastCommentIds = CommentIds;
        TaskInfo.LastCommentCount = CommentIds.Num();
    }
    
    TaskInfo.LastChecked = FDateTime::Now();
}

void FPMNotificationManager::ShowNotification(const FString& Title, const FString& SubText, const FString& TaskId, const FOnNotificationAction& OnAction)
{
    // Create notification info
    FNotificationInfo NotificationInfo(FText::FromString(Title));
    NotificationInfo.SubText = FText::FromString(SubText);
    
    // Set duration
    NotificationInfo.FadeInDuration = 0.5f;
    NotificationInfo.FadeOutDuration = 2.0f;
    NotificationInfo.ExpireDuration = 15.0f;
    
    // Set icon
    NotificationInfo.Image = FAppStyle::GetBrush(TEXT("MessageLog.Note"));
    
    // Add action buttons
    NotificationInfo.ButtonDetails.Add(FNotificationButtonInfo(
        FText::FromString(TEXT("View Task")),
        FText::FromString(TEXT("Open this task")),
        FSimpleDelegate::CreateLambda([OnAction, TaskId]()
        {
            OnAction.ExecuteIfBound(TaskId, TEXT("ViewTask"));
        })
    ));
    
    NotificationInfo.ButtonDetails.Add(FNotificationButtonInfo(
        FText::FromString(TEXT("Dismiss")),
        FText::FromString(TEXT("Dismiss this notification")),
        FSimpleDelegate::CreateLambda([OnAction, TaskId]()
        {
            OnAction.ExecuteIfBound(TaskId, TEXT("Dismiss"));
        })
    ));
    
    // Show the notification
  FSlateNotificationManager::Get().AddNotification(NotificationInfo);
    
    UE_LOG(LogTemp, Warning, TEXT("Showed PM notification: %s - %s"), *Title, *SubText);
}

UWorld* FPMNotificationManager::GetWorld() const
{
    if (GEngine && GEngine->GetWorldContexts().Num() > 0)
    {
        return GEngine->GetWorldContexts()[0].World();
    }
    return nullptr;
}
