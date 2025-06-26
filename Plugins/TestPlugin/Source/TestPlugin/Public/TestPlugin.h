#pragma once

#include "CoreMinimal.h"
#include "JiraTaskManager.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "Framework/Commands/UICommandList.h"
#include "SWebBrowser.h"

// Forward declarations
class FJiraApiClient;
class FTimeTrackingManager;
class FJiraTaskManager;
class SVerticalBox;
class SEditableTextBox;
class STextBlock;

/**
 * Main plugin module - handles UI coordination and high-level flow
 * Delegates specific functionality to specialized managers
 */
class FTestPluginModule : public IModuleInterface, public TSharedFromThis<FTestPluginModule>
{
public:
    /** IModuleInterface implementation */
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

    /** Command handlers */
    void PluginButtonClicked();
    void RegisterMenus();

private:
    // UI State Management
    enum class EPluginState
    {
        Disconnected,
        Connected
    };
    
    enum class EActiveTab
    {
        CurrentSprint,
        Backlog,
        Completed
    };
    
    EPluginState CurrentState;
    EActiveTab CurrentActiveTab;
    
    // Core managers
    TSharedPtr<FJiraApiClient> ApiClient;
    TSharedPtr<FTimeTrackingManager> TimeManager;
    TSharedPtr<FJiraTaskManager> TaskManager;
    
    // UI Commands
    TSharedPtr<FUICommandList> PluginCommands;
    
    // Main UI widgets
    TSharedPtr<SVerticalBox> MainContentBox;
    TSharedPtr<SVerticalBox> CurrentTasksBox;
    TSharedPtr<SBox> TimeProgressBar;
    
    // Login widgets
    TSharedPtr<SEditableTextBox> ServerUrlTextBox;
    TSharedPtr<SEditableTextBox> EmailTextBox;
    TSharedPtr<SEditableTextBox> TokenTextBox;
    TSharedPtr<STextBlock> StatusTextBlock;
    
    // UI Creation
    TSharedRef<SDockTab> OnSpawnPluginTab(const FSpawnTabArgs& SpawnTabArgs);
    TSharedRef<SWidget> CreateLoginInterface();
    TSharedRef<SWidget> CreateConnectedInterface();
    TSharedRef<SWidget> CreateTabButtons();
    TSharedRef<SWidget> CreateTaskDisplayArea();
    TSharedRef<SWidget> CreateHeaderWithProgressBar();
    
    // State transitions
    void TransitionToConnected();
    void TransitionToDisconnected();
    
    // Connection handling
    FReply OnConnectClicked();
    void OnConnectionResult(bool bSuccess, const FString& Response);
    
    // Tab switching
    void SwitchToTab(EActiveTab NewTab);
    FReply OnCurrentSprintTabClicked();
    FReply OnBacklogTabClicked();
    FReply OnCompletedTabClicked();
    FReply RefreshCurrentTab();
    
    // Task loading callbacks
    void OnTasksLoaded(const TArray<TSharedPtr<FJsonObject>>& Tasks);
    void OnTaskAction(const FString& IssueKey, const FString& ActionName);
    
    // Time tracking callbacks
    void OnTimeExpired(const FString& IssueKey);
    void ShowTimeExpiredDialog(const FString& IssueKey);
    void ShowEstimateDialog(const FString& IssueKey);
    void ShowReestimateDialog(const FString& IssueKey);
    
    // Progress bar integration
    TOptional<float> GetTimeProgressPercent() const;
    FSlateColor GetTimeProgressColor() const;
    
    // Utility
    void UpdateUI();
    void ClearTaskDisplay();
    void ShowTasksInUI(const TArray<TSharedPtr<FJsonObject>>& Tasks);

    // Add these new members for description handling
    TSharedPtr<SWebBrowser> DescriptionBrowser;
    FString CurrentSelectedTaskKey;
    
    // New members for description handling
    TSharedPtr<STextBlock> DescriptionTextBlock;  // Add this fallback widget
   
    
    // Method declarations
    TSharedRef<SWidget> CreateTaskDetailPanel();
    TSharedRef<SWidget> CreateClickableTaskWidget(const FJiraTask& Task);
    void OnTaskSelected(const FString& TaskKey);
    void LoadTaskDescription(const FString& TaskKey);
    void OnTaskDescriptionLoaded(const FString& TaskKey, const FString& Description);
    FString ConvertJiraMarkupToHTML(const FString& JiraContent);
    FString GetTaskDescriptionHTML(const FString& Description, const FString& TaskKey);

    // Add these to your private section
    FString CurrentTaskDescription;
    TArray<TSharedPtr<FJsonObject>> CurrentTaskComments;

    void OnTaskCommentsLoaded(const FString& TaskKey, bool bSuccess, const FString& Response);
    void DisplayTaskContent(const FString& TaskKey, const FString& Description, const TArray<TSharedPtr<FJsonObject>>& Comments);
    FString FormatCommentsAsHTML(const TArray<TSharedPtr<FJsonObject>>& Comments);
    FString FormatSingleComment(const TSharedPtr<FJsonObject>& Comment);
    FString GetTaskDescriptionWithCommentsHTML(const FString& Description, const TArray<TSharedPtr<FJsonObject>>& Comments, const FString& TaskKey);
};