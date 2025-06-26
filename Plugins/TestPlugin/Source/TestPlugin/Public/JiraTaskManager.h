#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Dom/JsonObject.h"

class FJiraApiClient;
class FTimeTrackingManager;

DECLARE_DELEGATE_OneParam(FOnTasksLoaded, const TArray<TSharedPtr<FJsonObject>>& /* Tasks */);
DECLARE_DELEGATE_TwoParams(FOnTaskAction, const FString& /* IssueKey */, const FString& /* ActionName */);

/**
 * Represents a single Jira task with all its properties
 */
struct TESTPLUGIN_API FJiraTask
{
    FString IssueKey;
    FString Summary;
    FString StatusName;
    FString IssueTypeName;
    FString PriorityName;
    FString AssigneeName;
    
    // Parsed from JSON for convenience
    static FJiraTask FromJson(TSharedPtr<FJsonObject> IssueObject);
	bool IsValid() const { return !IssueKey.IsEmpty() && !Summary.IsEmpty(); }
};

/**
 * Represents available transitions for a task
 */
struct TESTPLUGIN_API FJiraTransition
{
    FString TransitionId;
    FString TransitionName;
    
    FJiraTransition() = default;
    FJiraTransition(const FString& InId, const FString& InName) 
        : TransitionId(InId), TransitionName(InName) {}
};

/**
 * Manages Jira task operations and UI creation
 * Handles task loading, filtering, UI generation, and task actions
 */
class TESTPLUGIN_API FJiraTaskManager
{
public:
    FJiraTaskManager(TSharedPtr<FJiraApiClient> InApiClient, TSharedPtr<FTimeTrackingManager> InTimeManager);
    ~FJiraTaskManager();

    // Task loading
    void LoadCurrentSprintTasks(FOnTasksLoaded OnLoaded);
    void LoadBacklogTasks(FOnTasksLoaded OnLoaded);
    void LoadCompletedTasks(FOnTasksLoaded OnLoaded);
    void RefreshAllTasks();
    
    // Task operations
    void TransitionTask(const FString& IssueKey, const FString& TransitionId, const FString& TransitionName);
    void MarkTaskAsComplete(const FString& IssueKey);
    void FetchTransitionsForTask(const FString& IssueKey);
    
    // Estimate operations
    void SetTaskEstimate(const FString& IssueKey, const FString& EstimateString);
    void ReestimateTask(const FString& IssueKey, const FString& NewEstimateString);
    
    // UI Generation
    TSharedRef<SWidget> CreateTaskWidget(const FJiraTask& Task);
    TSharedRef<SWidget> CreateEstimateWidget(const FString& IssueKey);
    TSharedRef<SWidget> CreateTransitionDropdown(const FString& IssueKey, const FString& CurrentStatus);
    
    // Task filtering and sorting
    void SortTasksByPriority(TArray<FJiraTask>& Tasks);
    TArray<FJiraTask> FilterTasksByStatus(const TArray<FJiraTask>& Tasks, const TArray<FString>& StatusFilters);
    
    // Color helpers for UI
    static FLinearColor GetStatusColor(const FString& StatusName);
    static FLinearColor GetPriorityColor(const FString& PriorityName);
    
    // Callbacks
    void SetTaskActionCallback(FOnTaskAction InCallback) { OnTaskAction = InCallback; }

	// Add this to the public section:
	void ReopenCompletedTask(const FString& IssueKey);
private:
    // Dependencies
    TSharedPtr<FJiraApiClient> ApiClient;
    TSharedPtr<FTimeTrackingManager> TimeManager;
    
	// Task data// Instead of this:
	TMap<FString, TArray<TSharedPtr<FJiraTransition>>> TaskTransitionOptions;

	// Add this:
	TArray<TSharedPtr<FJiraTransition>> CurrentTransitionOptions; // For the active dropdown
    
    // Callbacks
    FOnTaskAction OnTaskAction;
    
    // JSON parsing helpers
    TArray<FJiraTask> ParseTasksFromResponse(const FString& ResponseBody);
    TArray<TSharedPtr<FJiraTransition>> ParseTransitionsFromResponse(const FString& ResponseBody);
    
    // Task action handlers
    void HandleTransitionResponse(const FString& IssueKey, const FString& TransitionName, bool bSuccess, const FString& Response);
    void HandleEstimateResponse(const FString& IssueKey, const FString& EstimateString, bool bSuccess, const FString& Response);
    
    // UI helpers
    TSharedRef<SWidget> CreateTaskInfoRow(const FJiraTask& Task);
    TSharedRef<SWidget> CreateTaskActionsRow(const FJiraTask& Task);
};