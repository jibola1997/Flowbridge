#pragma once

#include "CoreMinimal.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"

DECLARE_DELEGATE_TwoParams(FOnJiraRequestComplete, bool /* bSuccess */, const FString& /* ResponseBody */);
DECLARE_DELEGATE_TwoParams(FOnTaskDetailsLoaded, const FString&, const FString&);

/**
 * Handles all HTTP communication with Jira API
 * Centralized authentication, request building, and response handling
 */
class TESTPLUGIN_API FJiraApiClient
{
public:
    FJiraApiClient();
    ~FJiraApiClient();

    // Connection management
    bool Connect(const FString& ServerUrl, const FString& Email, const FString& Token);
    void Disconnect();
    bool IsConnected() const { return bIsConnected; }
    
    // Getters for connection info
    const FString& GetServerUrl() const { return ConnectedServerUrl; }
    const FString& GetEmail() const { return ConnectedEmail; }

    // Task operations
    void GetCurrentSprintTasks(FOnJiraRequestComplete OnComplete);
    void GetBacklogTasks(FOnJiraRequestComplete OnComplete);
    void GetCompletedTasks(FOnJiraRequestComplete OnComplete);
    void GetTaskTransitions(const FString& IssueKey, FOnJiraRequestComplete OnComplete);
	void GetTaskDetails(const FString& TaskKey, FOnTaskDetailsLoaded OnComplete);
	void GetTaskComments(const FString& IssueKey, FOnJiraRequestComplete OnComplete);
    
    // Task modifications
    void TransitionTask(const FString& IssueKey, const FString& TransitionId, FOnJiraRequestComplete OnComplete);
    void UpdateTaskEstimate(const FString& IssueKey, const FString& EstimateString, FOnJiraRequestComplete OnComplete);
    void UpdateTaskReestimate(const FString& IssueKey, const FString& NewEstimateString, FOnJiraRequestComplete OnComplete);
    void LogWorkToTask(const FString& IssueKey, const FString& TimeSpentString, FOnJiraRequestComplete OnComplete);

	void PostCommentToTask(const FString& IssueKey, const FString& CommentText, FOnJiraRequestComplete OnComplete);

	// Add to public section
	void CreateTask(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, FOnJiraRequestComplete OnComplete);
	void CreateTaskWithProject(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, FOnJiraRequestComplete OnComplete);
	void CreateTaskWithAssignment(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, const FString& ProjectKey, bool bAssignToMe, FOnJiraRequestComplete OnComplete);
	
	void GetUserProjects(FOnJiraRequestComplete OnComplete);
	void SetCurrentProject(const FString& ProjectKey) { CurrentProjectKey = ProjectKey;}; 
	FString SelectedProjectKey;
	FString CurrentProjectKey;
	
	void GetCurrentUser(FOnJiraRequestComplete OnComplete);
	void GetCurrentSprint(FOnJiraRequestComplete OnComplete);
	void AddTaskToCurrentSprint(const FString& IssueKey, FOnJiraRequestComplete OnComplete);

	TSharedRef<IHttpRequest> CreateAuthorizedRequest(const FString& Url, const FString& Verb = TEXT("GET"));

	
private:
    // Connection state
    bool bIsConnected;
    FString ConnectedServerUrl;
    FString ConnectedEmail;
    FString ConnectedToken;

    
    // Helper methods
   
    void SetupBasicAuth(TSharedRef<IHttpRequest> Request);
    FString BuildJQL(const FString& BaseQuery);
    
    // Request builders
    FString CreateTransitionJson(const FString& TransitionId);
    FString CreateEstimateJson(const FString& EstimateString);
    FString CreateReestimateJson(const FString& NewEstimateString);
    FString CreateWorklogJson(const FString& TimeSpentString);
};