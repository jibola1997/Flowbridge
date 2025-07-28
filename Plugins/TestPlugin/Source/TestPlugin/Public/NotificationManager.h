#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "TimerManager.h"


// Notification types
UENUM()
enum class EPMNotificationType : uint8
{
    TaskAssigned,
    CommentAdded
};

// Forward declarations
DECLARE_DELEGATE_TwoParams(FOnNotificationAction, const FString& /* ItemId */, const FString& /* ActionName */);

class TESTPLUGIN_API FPMNotificationManager
{
public:
    FPMNotificationManager();
    ~FPMNotificationManager();

    // Core functionality
    void StartPolling();
    void StopPolling();
    void SetPollingInterval(float IntervalSeconds);
    
    // Item tracking - simplified for now
    void AddTrackedTask(const FString& TaskId);
    void RemoveTrackedTask(const FString& TaskId);
    void ClearAllTrackedTasks();
    
    // Notification display
    void ShowNotification(const FString& Title, const FString& SubText, const FString& TaskId, const FOnNotificationAction& OnAction);
    
    // Settings
    void SetNotificationsEnabled(bool bEnabled);
    bool AreNotificationsEnabled() const { return bNotificationsEnabled; }
    
    // Notification type toggles
    void SetNotificationTypeEnabled(EPMNotificationType NotificationType, bool bEnabled);
    bool IsNotificationTypeEnabled(EPMNotificationType NotificationType) const;

    // Add this new setter method
    void SetTaskAndCommentCheckCallback(TFunction<void(const FString&, TFunction<void(bool, const FString&, const FString&, const TArray<FString>&, const FString&, const FString&)>)> Callback);
private:
    // Polling system
    FTimerHandle PollingTimerHandle;
    float PollingIntervalSeconds;
    bool bNotificationsEnabled;
    
    // Notification type settings
    TMap<EPMNotificationType, bool> NotificationTypeSettings;
    
    // Tracked tasks with their state
    struct FTrackedTaskInfo
    {
        FString TaskId;
        FDateTime LastChecked;
        bool bWasAssignedToMe;
        int32 LastCommentCount;
        TArray<FString> LastCommentIds;
        
        FTrackedTaskInfo()
            : LastChecked(FDateTime::MinValue())
            , bWasAssignedToMe(false)
            , LastCommentCount(0)
        {}
        
        FTrackedTaskInfo(const FString& InTaskId)
            : TaskId(InTaskId)
            , LastChecked(FDateTime::Now())
            , bWasAssignedToMe(false)
            , LastCommentCount(0)
        {}
    };
    
    TMap<FString, FTrackedTaskInfo> TrackedTasks;
    
    
    // Internal methods
    void CheckForUpdates();
    void CheckTaskAssignment(const FString& TaskId);
    void CheckTaskComments(const FString& TaskId);
    void OnTaskAssignmentChecked(const FString& TaskId, bool bSuccess, const FString& AssigneeEmail, const FString& TaskSummary);
    void OnTaskCommentsChecked(const FString& TaskId, bool bSuccess, const TArray<FString>& CommentIds, const FString& LatestAuthor, const FString& LatestCommentText);
    UWorld* GetWorld() const;

    // Add this new callback type (replace the old separate ones)
    TFunction<void(const FString&, TFunction<void(bool, const FString&, const FString&, const TArray<FString>&, const FString&, const FString&)>)> TaskAndCommentCheckCallback;

    // Add this new method declaration
    void CheckTaskData(const FString& TaskId);
    void OnTaskDataChecked(const FString& TaskId, bool bSuccess, const FString& AssigneeEmail, const FString& TaskSummary, const TArray<FString>& CommentIds, const FString& LatestAuthor, const FString& LatestCommentText);

   
};