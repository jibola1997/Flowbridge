#include "TestPlugin.h"
#include "TestPluginStyle.h"
#include "TestPluginCommands.h"
#include "JiraApiClient.h"
#include "TimeTrackingManager.h"
#include "JiraTaskManager.h"
#include "NotificationManager.h"

#include "SlateBasics.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "SWebBrowser.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Framework/Docking/TabManager.h"

static const FName TestPluginTabName("TestPlugin");

#define LOCTEXT_NAMESPACE "FTestPluginModule"

void FTestPluginModule::StartupModule()
{
	// Initialize style and commands
	FTestPluginStyle::Initialize();
	FTestPluginStyle::ReloadTextures();
	FTestPluginCommands::Register();
	
	// Create command list
	PluginCommands = MakeShareable(new FUICommandList);
	PluginCommands->MapAction(
		FTestPluginCommands::Get().OpenPluginWindow,
		FExecuteAction::CreateRaw(this, &FTestPluginModule::PluginButtonClicked),
		FCanExecuteAction());

	// Register menus and tab
	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FTestPluginModule::RegisterMenus));
	
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TestPluginTabName, FOnSpawnTab::CreateRaw(this, &FTestPluginModule::OnSpawnPluginTab))
		.SetDisplayName(LOCTEXT("FTestPluginTabTitle", "Jira Integration"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);

	// Initialize managers
	ApiClient = MakeShared<FJiraApiClient>();
	TimeManager = MakeShared<FTimeTrackingManager>();
	TaskManager = MakeShared<FJiraTaskManager>(ApiClient, TimeManager);
	
	// Set up callbacks
	TimeManager->SetTimeExpiredCallback(FOnTimeExpired::CreateRaw(this, &FTestPluginModule::OnTimeExpired));
	TaskManager->SetTaskActionCallback(FOnTaskAction::CreateRaw(this, &FTestPluginModule::OnTaskAction));
	
	// Initialize state
	CurrentState = EPluginState::Disconnected;
	CurrentActiveTab = EActiveTab::CurrentSprint;
	CurrentSelectedTaskKey = TEXT("");

	// Initialize notification system
	NotificationManager = MakeShareable(new FPMNotificationManager());
	SetupNotificationCallbacks();
    
	UE_LOG(LogTemp, Warning, TEXT("PM notification system initialized"));
}


void FTestPluginModule::ShutdownModule()
{
	// Cleanup
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	
	FTestPluginStyle::Shutdown();
	FTestPluginCommands::Unregister();
	
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TestPluginTabName);

	// Cleanup notification system
	if (NotificationManager.IsValid())
	{
		NotificationManager->StopPolling();
		NotificationManager->ClearAllTrackedTasks();
		NotificationManager.Reset();
	}
	// Reset managers
	TaskManager.Reset();
	TimeManager.Reset();
	ApiClient.Reset();
}

TSharedRef<SDockTab> FTestPluginModule::OnSpawnPluginTab(const FSpawnTabArgs& SpawnTabArgs)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.ContentPadding(5)
		.OnCanCloseTab(SDockTab::FCanCloseTab::CreateLambda([]() { return true; }))
		[
			SNew(SBox)
			.MinDesiredWidth(1200.0f)  // Set minimum width
			.MinDesiredHeight(800.0f)  // Set minimum height
			[
				SAssignNew(MainContentBox, SVerticalBox)
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					CreateLoginInterface()
				]
			]
		];
}

void FTestPluginModule::PluginButtonClicked()
{
	FGlobalTabmanager::Get()->TryInvokeTab(TestPluginTabName);
}

void FTestPluginModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	{
		UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window");
		{
			FToolMenuSection& Section = Menu->FindOrAddSection("WindowLayout");
			Section.AddMenuEntryWithCommandList(FTestPluginCommands::Get().OpenPluginWindow, PluginCommands);
		}
	}

	{
		UToolMenu* ToolbarMenu = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar");
		{
			FToolMenuSection& Section = ToolbarMenu->FindOrAddSection("Settings");
			{
				FToolMenuEntry& Entry = Section.AddEntry(FToolMenuEntry::InitToolBarButton(FTestPluginCommands::Get().OpenPluginWindow));
				Entry.SetCommandList(PluginCommands);
			}
		}
	}
}

// UI Creation Methods

TSharedRef<SWidget> FTestPluginModule::CreateLoginInterface()
{
	return SNew(SVerticalBox)
		
		// Title
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("JiraConnectionTitle", "Connect to Jira"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
		]
		
		// Server URL
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.3f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ServerLabel", "Server:"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.7f)
			[
				SAssignNew(ServerUrlTextBox, SEditableTextBox)
				.Text(FText::FromString("https://yourcompany.atlassian.net"))
			]
		]
		
		// Email
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.3f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("EmailLabel", "Email:"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.7f)
			[
				SAssignNew(EmailTextBox, SEditableTextBox)
			]
		]
		
		// Token
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.3f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("TokenLabel", "API Token:"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.7f)
			[
				SAssignNew(TokenTextBox, SEditableTextBox)
				.IsPassword(true)
			]
		]
		
		// Project Selection
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.3f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ProjectLabel", "Project:"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.7f)
			[
				SAssignNew(ProjectComboBox, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&ProjectOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option) -> TSharedRef<SWidget>
				{
					if (Option.IsValid())
					{
						return SNew(STextBlock).Text(FText::FromString(*Option));
					}
					return SNew(STextBlock).Text(LOCTEXT("LoadingProjects", "Loading..."));
				})
				.Content()
				[
					SNew(STextBlock)
					.Text_Lambda([this]() -> FText
					{
						if (ProjectComboBox.IsValid())
						{
							auto Selected = ProjectComboBox->GetSelectedItem();
							if (Selected.IsValid())
							{
								return FText::FromString(*Selected);
							}
						}
						return LOCTEXT("SelectProject", "Select Project...");
					})
				]
				.IsEnabled_Lambda([this]() -> bool
				{
					return ProjectOptions.Num() > 0;
				})
			]
		]
		
		// Load Projects Button
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(SButton)
			.Text(LOCTEXT("LoadProjectsButton", "Load Projects"))
			.OnClicked_Lambda([this]() -> FReply {
				return OnLoadProjectsClicked();
			})
			.IsEnabled_Lambda([this]() -> bool
			{
				return !ServerUrlTextBox->GetText().IsEmpty() && 
					   !EmailTextBox->GetText().IsEmpty() && 
					   !TokenTextBox->GetText().IsEmpty();
			})
		]
		
		// Connect Button
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 10)
		[
			SNew(SButton)
			.Text(LOCTEXT("ConnectButton", "Connect"))
			.OnClicked_Lambda([this]() -> FReply {
				return OnConnectClicked();
			})
			.IsEnabled_Lambda([this]() -> bool
			{
				return ProjectComboBox.IsValid() && ProjectComboBox->GetSelectedItem().IsValid();
			})
		]
		
		// Status
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SAssignNew(StatusTextBlock, STextBlock)
			.Text(LOCTEXT("StatusNotConnected", "Status: Not connected"))
		]
		
		// Spacer
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSpacer)
		];
}

FReply FTestPluginModule::OnLoadProjectsClicked()
{
FString ServerUrl = ServerUrlTextBox->GetText().ToString();
	FString Email = EmailTextBox->GetText().ToString();
	FString Token = TokenTextBox->GetText().ToString();
	
	if (ServerUrl.IsEmpty() || Email.IsEmpty() || Token.IsEmpty())
	{
		StatusTextBlock->SetText(LOCTEXT("StatusError", "Status: Please fill in all fields"));
		return FReply::Handled();
	}
	
	StatusTextBlock->SetText(LOCTEXT("StatusLoadingProjects", "Status: Loading projects..."));
	
	// Create temporary API client to load projects
	if (!ApiClient.IsValid())
	{
		ApiClient = MakeShared<FJiraApiClient>();
	}
	
	// Connect and load projects
	bool bConnected = ApiClient->Connect(ServerUrl, Email, Token);
	if (bConnected)
	{
		ApiClient->GetUserProjects(FOnJiraRequestComplete::CreateLambda([this](bool bSuccess, const FString& Response)
		{
			UE_LOG(LogTemp, Warning, TEXT("GetUserProjects - Success: %s"), bSuccess ? TEXT("TRUE") : TEXT("FALSE"));
			UE_LOG(LogTemp, Warning, TEXT("GetUserProjects - Response: %s"), *Response);
			
			if (bSuccess)
			{
				// Clear existing options
				ProjectOptions.Empty();
				ProjectKeys.Empty();
				
				// Parse projects
				TSharedPtr<FJsonObject> JsonObject;
				TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
				
				if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
				{
					UE_LOG(LogTemp, Warning, TEXT("JSON parsed successfully"));
					
					// Log all fields in the response
					for (auto& Field : JsonObject->Values)
					{
						UE_LOG(LogTemp, Warning, TEXT("Response field: %s"), *Field.Key);
					}
					
					const TArray<TSharedPtr<FJsonValue>>* ProjectsArray;
					if (JsonObject->TryGetArrayField(TEXT("values"), ProjectsArray))
					{
						UE_LOG(LogTemp, Warning, TEXT("Found 'values' array with %d projects"), ProjectsArray->Num());
						
						for (const auto& ProjectValue : *ProjectsArray)
						{
							auto ProjectObj = ProjectValue->AsObject();
							FString ProjectKey = ProjectObj->GetStringField("key");
							FString ProjectName = ProjectObj->GetStringField("name");
							
							UE_LOG(LogTemp, Warning, TEXT("Project: %s (%s)"), *ProjectName, *ProjectKey);
							
							ProjectOptions.Add(MakeShared<FString>(ProjectKey));
						}
						
						// Refresh the combo box
						if (ProjectComboBox.IsValid())
						{
							ProjectComboBox->RefreshOptions();
							if (ProjectOptions.Num() > 0)
							{
								ProjectComboBox->SetSelectedItem(ProjectOptions[0]);
							}
						}
						
						StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Status: Found %d projects"), ProjectOptions.Num())));
					}
					else
					{
						UE_LOG(LogTemp, Warning, TEXT("No 'values' field found in response"));
						StatusTextBlock->SetText(LOCTEXT("StatusNoProjects", "Status: No projects found"));
					}
				}
				else
				{
					UE_LOG(LogTemp, Error, TEXT("Failed to parse JSON response"));
					StatusTextBlock->SetText(LOCTEXT("StatusParseError", "Status: Failed to parse response"));
				}
			}
			else
			{
				StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Status: Failed - %s"), *Response)));
			}
		}));
	}
	else
	{
		StatusTextBlock->SetText(LOCTEXT("StatusConnectionError", "Status: Failed to connect"));
	}
	
	return FReply::Handled();
}


TSharedRef<SWidget> FTestPluginModule::CreateConnectedInterface()
{
	return SNew(SVerticalBox)
		
		// Header with progress bar - TALLER HEIGHT for text
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 5)
		[
			SNew(SBox)
			.HeightOverride(35.0f)
			[
				CreateHeaderWithProgressBar()
			]
		]
		
		// Main content with tabs
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SHorizontalBox)
			
			// Tab buttons
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				CreateTabButtons()
			]
			
			// Task display area
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				CreateTaskDisplayArea()
			]
		];
}

TSharedRef<SWidget> FTestPluginModule::CreateHeaderWithProgressBar()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.Padding(10, 5)
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() -> FText {
				if (ApiClient.IsValid() && ApiClient->IsConnected())
				{
					return FText::FromString(FString::Printf(TEXT("Connected to: %s"), *ApiClient->GetServerUrl()));
				}
				return LOCTEXT("NotConnected", "Not connected");
			})
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
			.AutoWrapText(false)
		]
		
		// Progress bar
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(5, 0)
		[
			SNew(SBox)
			.WidthOverride(250.0f)
			.HeightOverride(8.0f)
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
				.Padding(FMargin(1))
				[
					SNew(SProgressBar)
					.Percent_Lambda([this]() -> TOptional<float> {
						return GetTimeProgressPercent();
					})
					.FillColorAndOpacity_Lambda([this]() -> FSlateColor {
						return GetTimeProgressColor();
					})
				]
			]
		]
		
		// Refresh button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(5, 0)
		[
			SNew(SBox)
			.HeightOverride(24.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("RefreshButton", "Refresh"))
				.OnClicked_Lambda([this]() -> FReply {
					return RefreshCurrentTab();
				})
			]
		]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(5, 0)
	[
	    SNew(SComboButton)
	    .ButtonContent()
	    [
	        SNew(STextBlock)
	        .Text(LOCTEXT("NotificationsButton", "📱"))
	        .ToolTipText(LOCTEXT("NotificationsTooltip", "Notification Settings"))
	    ]
	    .MenuContent()
	    [
	        SNew(SVerticalBox)
	        + SVerticalBox::Slot()
	        .AutoHeight()
	        .Padding(10, 5)
	        [
	            SNew(SCheckBox)
	            .IsChecked_Lambda([this]() -> ECheckBoxState {
	                return (NotificationManager.IsValid() && NotificationManager->AreNotificationsEnabled()) ? 
	                    ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	            })
	            .OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) {
	                if (NotificationManager.IsValid())
	                {
	                    NotificationManager->SetNotificationsEnabled(NewState == ECheckBoxState::Checked);
	                }
	            })
	            .Content()
	            [
	                SNew(STextBlock)
	                .Text(LOCTEXT("EnableNotificationsLabel", "Enable Notifications"))
	            ]
	        ]
	        + SVerticalBox::Slot()
	        .AutoHeight()
	        .Padding(10, 5)
	        [
	            SNew(SCheckBox)
	            .IsChecked_Lambda([this]() -> ECheckBoxState {
	                return (NotificationManager.IsValid() && NotificationManager->IsNotificationTypeEnabled(EPMNotificationType::TaskAssigned)) ? 
	                    ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	            })
	            .OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) {
	                if (NotificationManager.IsValid())
	                {
	                    NotificationManager->SetNotificationTypeEnabled(EPMNotificationType::TaskAssigned, NewState == ECheckBoxState::Checked);
	                }
	            })
	            .IsEnabled_Lambda([this]() -> bool {
	                return NotificationManager.IsValid() && NotificationManager->AreNotificationsEnabled();
	            })
	            .Content()
	            [
	                SNew(STextBlock)
	                .Text(LOCTEXT("TaskAssignedLabel", "Task Assignments"))
	            ]
	        ]
	        + SVerticalBox::Slot()
	        .AutoHeight()
	        .Padding(10, 5)
	        [
	            SNew(SCheckBox)
	            .IsChecked_Lambda([this]() -> ECheckBoxState {
	                return (NotificationManager.IsValid() && NotificationManager->IsNotificationTypeEnabled(EPMNotificationType::CommentAdded)) ? 
	                    ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	            })
	            .OnCheckStateChanged_Lambda([this](ECheckBoxState NewState) {
	                if (NotificationManager.IsValid())
	                {
	                    NotificationManager->SetNotificationTypeEnabled(EPMNotificationType::CommentAdded, NewState == ECheckBoxState::Checked);
	                }
	            })
	            .IsEnabled_Lambda([this]() -> bool {
	                return NotificationManager.IsValid() && NotificationManager->AreNotificationsEnabled();
	            })
	            .Content()
	            [
	                SNew(STextBlock)
	                .Text(LOCTEXT("CommentAddedLabel", "New Comments"))
	            ]
	        ]
	    ]
	]
		// Disconnect button
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.HeightOverride(24.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("DisconnectButton", "Disconnect"))
				.OnClicked_Lambda([this]() -> FReply {
					TransitionToDisconnected();
					return FReply::Handled();
				})
			]
			];
	
}

TSharedRef<SWidget> FTestPluginModule::CreateTabButtons()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.Padding(5)
		.AutoHeight()
		.Padding(0, 2)
		[
			SNew(SButton)
			.Text(LOCTEXT("CurrentSprintTab", "Current Sprint"))
			.OnClicked_Lambda([this]() -> FReply {
				return OnCurrentSprintTabClicked();
			})
		]
		
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 2)
		[
			SNew(SButton)
			.Text(LOCTEXT("BacklogTab", "Backlog"))
			.OnClicked_Lambda([this]() -> FReply {
				return OnBacklogTabClicked();
			})
		]
		
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSpacer)
		]
		
		// Create Task button - always available
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 2, 0, 10)  // Extra bottom padding to separate from Completed
		[
			SNew(SButton)
			.Text(LOCTEXT("CreateTaskButton", "Create Task"))
			.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
			.OnClicked_Lambda([this]() -> FReply {
				ShowCreateTaskDialog();
				return FReply::Handled();
			})
			.IsEnabled_Lambda([this]() -> bool {
				return ApiClient.IsValid() && ApiClient->IsConnected();
			})
			.ToolTipText(LOCTEXT("CreateTaskTooltip", "Create a new Jira task"))
		]
		
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 2)
		[
			SNew(SButton)
			.Text(LOCTEXT("CompletedTab", "Completed"))
			.OnClicked_Lambda([this]() -> FReply {
				return OnCompletedTabClicked();
			})
		];
}

TSharedRef<SWidget> FTestPluginModule::CreateTaskDisplayArea()
{
	return SNew(SHorizontalBox)
        
	   // Task list (left side)
	   + SHorizontalBox::Slot()
	   .FillWidth(0.6f)
	   [
		   SNew(SBorder)
		   .BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		   .Padding(10)
		   [
		   SNew(SScrollBox)
			.Orientation(Orient_Vertical)
			.ScrollBarAlwaysVisible(true)
			+ SScrollBox::Slot()
			[
				SAssignNew(CurrentTasksBox, SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(10)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("LoadingTasks", "Loading tasks..."))
				]
			]
		   ]
	   ]
        
	   // Task detail panel (right side)
	   + SHorizontalBox::Slot()
	   .FillWidth(0.4f)
	   .Padding(5, 0, 0, 0)
	   [
		   CreateTaskDetailPanel()
	   ];
}

TSharedRef<SWidget> FTestPluginModule::CreateTaskDetailPanel()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(10)
		[
			SNew(SVerticalBox)
            
			// Header with Add Comment button
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 10)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("TaskDetailsHeader", "Task Details"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("AddCommentButton", "Add Comment"))
					.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
					.OnClicked_Lambda([this]() -> FReply {
						if (!CurrentSelectedTaskKey.IsEmpty())
						{
							ShowAddCommentDialog(CurrentSelectedTaskKey);
						}
						return FReply::Handled();
					})
					.IsEnabled_Lambda([this]() -> bool {
						return !CurrentSelectedTaskKey.IsEmpty() && ApiClient.IsValid() && ApiClient->IsConnected();
					})
				]
			]
            
			// Browser widget (same as before)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(DescriptionBrowser, SWebBrowser)
				.InitialURL(TEXT(""))
				.ShowControls(false)
				.ShowAddressBar(false)
				.ShowErrorMessage(true)
				.SupportsTransparency(false)
				.OnLoadCompleted_Lambda([this]() {
					UE_LOG(LogTemp, Warning, TEXT("Browser load completed!"));
				})
				.OnLoadError_Lambda([this]() {
					UE_LOG(LogTemp, Error, TEXT("Browser load error occurred!"));
				})
				.OnUrlChanged_Lambda([this](const FText& NewURL) {
					UE_LOG(LogTemp, Warning, TEXT("Browser URL changed: %s"), *NewURL.ToString());
				})
			]
		];
}

void FTestPluginModule::ShowCreateTaskDialog()
{
	// Create task creation dialog
	TSharedPtr<SWindow> CreateTaskWindow = SNew(SWindow)
		.Title(LOCTEXT("CreateTaskTitle", "Create New Task"))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(500, 450))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedPtr<SEditableTextBox> SummaryTextBox;
	TSharedPtr<SMultiLineEditableTextBox> DescriptionTextBox;
	TSharedPtr<SCheckBox> AddToSprintCheckBox;
	TSharedPtr<SCheckBox> AssignToMeCheckBox;
	
	TSharedRef<SWidget> CreateTaskContent = SNew(SVerticalBox)
		// Summary (required)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 20, 20, 10)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("SummaryLabel", "Summary *"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 5, 0, 0)
			[
				SAssignNew(SummaryTextBox, SEditableTextBox)
				.HintText(LOCTEXT("SummaryHint", "Enter task summary..."))
			]
		]
		
		// Issue Type - simplified to text for now
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 10)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("IssueTypeLabel", "Issue Type: Task"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
		]
		
		// Description
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(20, 0, 20, 10)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("DescriptionLabel", "Description"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(0, 5, 0, 0)
			[
				SAssignNew(DescriptionTextBox, SMultiLineEditableTextBox)
				.HintText(LOCTEXT("DescriptionHint", "Enter task description..."))
				.AutoWrapText(true)
			]
		]
		
		// Assign to me checkbox
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 5)
		[
			SAssignNew(AssignToMeCheckBox, SCheckBox)
			.IsChecked(true) // Default to checked
			.Content()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AssignToMeLabel", "Assign to me"))
			]
		]
		
		// Add to Sprint checkbox
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 10)
		[
			SAssignNew(AddToSprintCheckBox, SCheckBox)
			.Content()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AddToSprintLabel", "Add to current sprint"))
			]
		]
		
		// Buttons
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 10, 20, 20)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SSpacer)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelCreateTask", "Cancel"))
				.OnClicked_Lambda([CreateTaskWindow]() -> FReply {
					if (CreateTaskWindow.IsValid())
					{
						CreateTaskWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("CreateTaskConfirm", "Create Task"))
				.OnClicked_Lambda([this, SummaryTextBox, DescriptionTextBox, AssignToMeCheckBox, AddToSprintCheckBox, CreateTaskWindow]() -> FReply {
					if (SummaryTextBox.IsValid())
					{
						FString Summary = SummaryTextBox->GetText().ToString().TrimStartAndEnd();
						if (!Summary.IsEmpty())
						{
							FString Description = DescriptionTextBox.IsValid() ? DescriptionTextBox->GetText().ToString() : TEXT("");
							bool bAssignToMe = AssignToMeCheckBox.IsValid() ? AssignToMeCheckBox->IsChecked() : false;
							bool bAddToSprint = AddToSprintCheckBox.IsValid() ? AddToSprintCheckBox->IsChecked() : false;
							
							CreateNewTask(Summary, Description, TEXT("Task"), TEXT("Medium"), bAssignToMe, bAddToSprint);
							
							if (CreateTaskWindow.IsValid())
							{
								CreateTaskWindow->RequestDestroyWindow();
							}
						}
					}
					return FReply::Handled();
				})
			]
		];

	CreateTaskWindow->SetContent(CreateTaskContent);
	
	TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddModalWindow(CreateTaskWindow.ToSharedRef(), ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(CreateTaskWindow.ToSharedRef());
	}
}

void FTestPluginModule::CreateNewTask(const FString& Summary, const FString& Description, const FString& IssueType, const FString& Priority, bool bAssignToMe, bool bAddToSprint)
{
	if (!ApiClient.IsValid() || !ApiClient->IsConnected())
    {
        UE_LOG(LogTemp, Error, TEXT("Cannot create task - not connected to Jira"));
        return;
    }
    
    UE_LOG(LogTemp, Warning, TEXT("Creating new task: %s (Type: %s, Project: %s, AssignToMe: %s, AddToSprint: %s)"), 
        *Summary, *IssueType, *SelectedProjectKey, bAssignToMe ? TEXT("YES") : TEXT("NO"), bAddToSprint ? TEXT("YES") : TEXT("NO"));
    
    // Call the API to create the task
    ApiClient->CreateTaskWithAssignment(Summary, Description, IssueType, Priority, SelectedProjectKey, bAssignToMe, 
        FOnJiraRequestComplete::CreateLambda([this, bAddToSprint, Summary](bool bSuccess, const FString& Response)
    {
        UE_LOG(LogTemp, Warning, TEXT("CreateTask callback - Success: %s"), bSuccess ? TEXT("TRUE") : TEXT("FALSE"));
        UE_LOG(LogTemp, Warning, TEXT("CreateTask response: %s"), *Response);
        
        if (bSuccess)
        {
            UE_LOG(LogTemp, Warning, TEXT("Task created successfully: %s"), *Response);
            
            // Parse the response to get the new task key
            TSharedPtr<FJsonObject> JsonObject;
            TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
            
            if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
            {
                FString NewTaskKey = JsonObject->GetStringField("key");
                UE_LOG(LogTemp, Warning, TEXT("New task key: %s"), *NewTaskKey);
                
                // If user wants to add to sprint, do that now
                if (bAddToSprint && !NewTaskKey.IsEmpty())
                {
                    UE_LOG(LogTemp, Warning, TEXT("Adding task %s to current sprint"), *NewTaskKey);
                    ApiClient->AddTaskToCurrentSprint(NewTaskKey, FOnJiraRequestComplete::CreateLambda([this, NewTaskKey](bool bSprintSuccess, const FString& SprintResponse)
                    {
                        if (bSprintSuccess)
                        {
                            UE_LOG(LogTemp, Warning, TEXT("Successfully added %s to current sprint"), *NewTaskKey);
                            SwitchToTab(EActiveTab::CurrentSprint);
                        }
                        else
                        {
                            UE_LOG(LogTemp, Warning, TEXT("Failed to add %s to sprint: %s"), *NewTaskKey, *SprintResponse);
                            // Still refresh, but go to backlog since it's not in sprint
                            SwitchToTab(EActiveTab::Backlog);
                        }
                    }));
                }
                else
                {
                    // No sprint assignment requested, refresh backlog
                    SwitchToTab(EActiveTab::Backlog);
                }
            }
        }
        else
        {
            UE_LOG(LogTemp, Error, TEXT("Failed to create task '%s': %s"), *Summary, *Response);
            
            // Show error message to user
            TSharedPtr<SWindow> ErrorWindow = SNew(SWindow)
                .Title(LOCTEXT("CreateTaskErrorTitle", "Task Creation Failed"))
                .SizingRule(ESizingRule::UserSized)
                .ClientSize(FVector2D(400, 200))
                .SupportsMaximize(false)
                .SupportsMinimize(false);

            TSharedRef<SWidget> ErrorContent = SNew(SVerticalBox)
                + SVerticalBox::Slot()
                .AutoHeight()
                .Padding(20, 20, 20, 10)
                [
                    SNew(STextBlock)
                    .Text(LOCTEXT("CreateTaskErrorHeader", "Failed to create task"))
                    .Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
                ]
                + SVerticalBox::Slot()
                .FillHeight(1.0f)
                .Padding(20, 0, 20, 20)
                [
                    SNew(SScrollBox)
                    + SScrollBox::Slot()
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(Response))
                        .AutoWrapText(true)
                    ]
                ]
                + SVerticalBox::Slot()
                .AutoHeight()
                .Padding(20, 0, 20, 20)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot()
                    .FillWidth(1.0f)
                    [
                        SNew(SSpacer)
                    ]
                    + SHorizontalBox::Slot()
                    .AutoWidth()
                    [
                        SNew(SButton)
                        .Text(LOCTEXT("CloseButton", "Close"))
                        .OnClicked_Lambda([ErrorWindow]() -> FReply {
                            if (ErrorWindow.IsValid())
                            {
                                ErrorWindow->RequestDestroyWindow();
                            }
                            return FReply::Handled();
                        })
                    ]
                ];

            ErrorWindow->SetContent(ErrorContent);
            
            TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
            if (ParentWindow.IsValid())
            {
                FSlateApplication::Get().AddModalWindow(ErrorWindow.ToSharedRef(), ParentWindow.ToSharedRef());
            }
            else
            {
                FSlateApplication::Get().AddWindow(ErrorWindow.ToSharedRef());
            }
        }
    }));
}

//add comment
void FTestPluginModule::ShowAddCommentDialog(const FString& TaskKey)
{
	// Create comment input dialog
	TSharedPtr<SWindow> CommentWindow = SNew(SWindow)
		.Title(FText::FromString(FString::Printf(TEXT("Add Comment to %s"), *TaskKey)))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(500, 300))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedPtr<SMultiLineEditableTextBox> CommentTextBox;
	
	TSharedRef<SWidget> CommentContent = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 20, 20, 10)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("Add comment to: %s"), *TaskKey)))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(20, 0, 20, 10)
		[
			SAssignNew(CommentTextBox, SMultiLineEditableTextBox)
			.HintText(LOCTEXT("CommentHint", "Enter your comment here..."))
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 20)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SSpacer)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelComment", "Cancel"))
				.OnClicked_Lambda([CommentWindow]() -> FReply {
					if (CommentWindow.IsValid())
					{
						CommentWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("PostComment", "Post Comment"))
				.OnClicked_Lambda([this, TaskKey, CommentTextBox, CommentWindow]() -> FReply {
					if (CommentTextBox.IsValid() && ApiClient.IsValid())
					{
						FString CommentText = CommentTextBox->GetText().ToString().TrimStartAndEnd();
						if (!CommentText.IsEmpty())
						{
							PostCommentToTask(TaskKey, CommentText);
							if (CommentWindow.IsValid())
							{
								CommentWindow->RequestDestroyWindow();
							}
						}
					}
					return FReply::Handled();
				})
			]
		];

	CommentWindow->SetContent(CommentContent);
	
	TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddModalWindow(CommentWindow.ToSharedRef(), ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(CommentWindow.ToSharedRef());
	}
}

void FTestPluginModule::PostCommentToTask(const FString& TaskKey, const FString& CommentText)
{
	if (!ApiClient.IsValid() || !ApiClient->IsConnected())
	{
		UE_LOG(LogTemp, Error, TEXT("Cannot post comment - not connected to Jira"));
		return;
	}
	
	UE_LOG(LogTemp, Warning, TEXT("Posting comment to %s: %s"), *TaskKey, *CommentText);
	
	// We'll implement this API call next
	ApiClient->PostCommentToTask(TaskKey, CommentText, FOnJiraRequestComplete::CreateLambda([this, TaskKey](bool bSuccess, const FString& Response)
	{
		if (bSuccess)
		{
			UE_LOG(LogTemp, Warning, TEXT("Comment posted successfully to %s"), *TaskKey);
			// Refresh comments to show the new one
			LoadTaskDescription(TaskKey);
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("Failed to post comment to %s: %s"), *TaskKey, *Response);
		}
	}));
}

// State Management

void FTestPluginModule::TransitionToConnected()
{
	CurrentState = EPluginState::Connected;
	if (MainContentBox.IsValid())
	{
		MainContentBox->ClearChildren();
		MainContentBox->AddSlot()
		.FillHeight(1.0f)
		[
			CreateConnectedInterface()
		];
		
		// Auto-load current sprint tasks
		SwitchToTab(EActiveTab::CurrentSprint);
	}
}

void FTestPluginModule::TransitionToDisconnected()
{
	CurrentState = EPluginState::Disconnected;
	CurrentSelectedTaskKey = TEXT("");
	
	if (ApiClient.IsValid())
	{
		ApiClient->Disconnect();
	}
	
	if (MainContentBox.IsValid())
	{
		MainContentBox->ClearChildren();
		MainContentBox->AddSlot()
		.FillHeight(1.0f)
		[
			CreateLoginInterface()
		];
	}

	// Clear notification tracking
	if (NotificationManager.IsValid())
	{
		NotificationManager->StopPolling();           // Stop the timer immediately
		NotificationManager->ClearAllTrackedTasks();  // Clear all tracked tasks
		UE_LOG(LogTemp, Warning, TEXT("Stopped all notifications due to disconnect"));
	}
    
	// Then disconnect API client
	if (ApiClient.IsValid())
	{
		ApiClient->Disconnect();
	}
	
}

// Connection Handling
FReply FTestPluginModule::OnConnectClicked()
{
	if (!ApiClient.IsValid() || !ProjectComboBox.IsValid())
	{
		return FReply::Handled();
	}
    
	auto SelectedItem = ProjectComboBox->GetSelectedItem();
	if (!SelectedItem.IsValid())
	{
		StatusTextBlock->SetText(LOCTEXT("StatusError", "Status: Please select a project"));
		return FReply::Handled();
	}
    
	// The selected item IS the project key
	SelectedProjectKey = *SelectedItem;
	UE_LOG(LogTemp, Warning, TEXT("Selected project: %s"), *SelectedProjectKey);

	// Set the project in the API client
	if (ApiClient.IsValid())
	{
		ApiClient->SetCurrentProject(SelectedProjectKey);
		// Also store it as CurrentProjectKey for consistency with existing JQL queries
		ApiClient->CurrentProjectKey = SelectedProjectKey;
	}
    
	StatusTextBlock->SetText(LOCTEXT("StatusConnecting", "Status: Connecting..."));
    
	// Test connection by getting current user info
	ApiClient->GetCurrentUser(FOnJiraRequestComplete::CreateLambda([this](bool bSuccess, const FString& Response)
	{
		if (bSuccess)
		{
			UE_LOG(LogTemp, Warning, TEXT("User info: %s"), *Response);
			TransitionToConnected();
		}
		else
		{
			StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Status: Connection test failed - %s"), *Response)));
		}
	}));
    
	return FReply::Handled();
}

void FTestPluginModule::OnConnectionResult(bool bSuccess, const FString& Response)
{
	if (bSuccess)
	{
		TransitionToConnected();
	}
	else
	{
		StatusTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Status: Connection failed - %s"), *Response)));
	}
}

// Tab Management

void FTestPluginModule::SwitchToTab(EActiveTab NewTab)
{
	CurrentActiveTab = NewTab;
	ClearTaskDisplay();
	
	// Clear description when switching tabs
	if (DescriptionBrowser.IsValid())
	{
		FString EmptyHTML = TEXT("<div style='padding:10px;color:#ccc;background:#2d2d30;font-family:Segoe UI;'>Select a task to view details</div>");
		DescriptionBrowser->LoadString(EmptyHTML, TEXT("data:text/html"));
	}
	CurrentSelectedTaskKey = TEXT("");
	
	if (!TaskManager.IsValid())
	{
		return;
	}
	
	switch (CurrentActiveTab)
	{
		case EActiveTab::CurrentSprint:
			TaskManager->LoadCurrentSprintTasks(FOnTasksLoaded::CreateRaw(this, &FTestPluginModule::OnTasksLoaded));
			break;
		case EActiveTab::Backlog:
			TaskManager->LoadBacklogTasks(FOnTasksLoaded::CreateRaw(this, &FTestPluginModule::OnTasksLoaded));
			break;
		case EActiveTab::Completed:
			TaskManager->LoadCompletedTasks(FOnTasksLoaded::CreateRaw(this, &FTestPluginModule::OnTasksLoaded));
			break;
	}
}

FReply FTestPluginModule::OnCurrentSprintTabClicked()
{
	SwitchToTab(EActiveTab::CurrentSprint);
	return FReply::Handled();
}

FReply FTestPluginModule::OnBacklogTabClicked()
{
	SwitchToTab(EActiveTab::Backlog);
	return FReply::Handled();
}

FReply FTestPluginModule::OnCompletedTabClicked()
{
	SwitchToTab(EActiveTab::Completed);
	return FReply::Handled();
}

FReply FTestPluginModule::RefreshCurrentTab()
{
	SwitchToTab(CurrentActiveTab);
	return FReply::Handled();
}

// Task Management Callbacks

void FTestPluginModule::OnTasksLoaded(const TArray<TSharedPtr<FJsonObject>>& Tasks)
{
	ShowTasksInUI(Tasks);
}

void FTestPluginModule::OnTaskAction(const FString& IssueKey, const FString& ActionName)
{
	if (ActionName == TEXT("ShowEstimateDialog"))
	{
		ShowEstimateDialog(IssueKey);
	}
	else if (ActionName == TEXT("ShowReestimateDialog"))
	{
		ShowReestimateDialog(IssueKey);
	}
	else if (ActionName == TEXT("RefreshTasks"))
	{
		RefreshCurrentTab();
	}
	else if (ActionName == TEXT("TaskSelected"))
	{
		OnTaskSelected(IssueKey);
	}
}

// Task Selection and Description Loading

void FTestPluginModule::OnTaskSelected(const FString& TaskKey)
{
	CurrentSelectedTaskKey = TaskKey;
	LoadTaskDescription(TaskKey);
}

void FTestPluginModule::LoadTaskDescription(const FString& TaskKey)
{
	if (!ApiClient.IsValid() || !ApiClient->IsConnected())
	{
		return;
	}
	
	// Show loading state
	if (DescriptionBrowser.IsValid())
	{
		FString LoadingHTML = GetTaskDescriptionHTML(TEXT("Loading task details..."), TaskKey);
		DescriptionBrowser->LoadString(LoadingHTML, TEXT("data:text/html"));
	}
	
	ApiClient->GetTaskDetails(TaskKey, FOnTaskDetailsLoaded::CreateRaw(this, &FTestPluginModule::OnTaskDescriptionLoaded));
}

void FTestPluginModule::OnTaskDescriptionLoaded(const FString& TaskKey, const FString& Description)
{
	if (TaskKey != CurrentSelectedTaskKey || !DescriptionBrowser.IsValid())
	{
		return; // User selected a different task while loading
	}
    
	// Store description and load comments
	CurrentTaskDescription = Description;
    
	// Load comments and then display everything together
	if (ApiClient.IsValid())
	{
		ApiClient->GetTaskComments(TaskKey, FOnJiraRequestComplete::CreateLambda([this, TaskKey](bool bSuccess, const FString& Response)
		{
			OnTaskCommentsLoaded(TaskKey, bSuccess, Response);
		}));
	}
	else
	{
		// No API client, just show description
		FString HTMLContent = GetTaskDescriptionHTML(CurrentTaskDescription, TaskKey);
		DescriptionBrowser->LoadString(HTMLContent, TEXT("data:text/html"));
	}
}

void FTestPluginModule::OnTaskCommentsLoaded(const FString& TaskKey, bool bSuccess, const FString& Response)
{
	if (TaskKey != CurrentSelectedTaskKey || !DescriptionBrowser.IsValid())
	{
		return;
	}

	// DEBUG: Log the raw response
	UE_LOG(LogTemp, Warning, TEXT("=== RAW COMMENTS RESPONSE ==="));
	UE_LOG(LogTemp, Warning, TEXT("%s"), *Response);
	UE_LOG(LogTemp, Warning, TEXT("=== END RAW RESPONSE ==="));
	
	// Parse comments
	TArray<TSharedPtr<FJsonObject>> Comments;
	if (bSuccess)
	{
		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
        
		if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* CommentsArray;
			if (JsonObject->TryGetArrayField(TEXT("comments"), CommentsArray))
			{
				for (const TSharedPtr<FJsonValue>& CommentValue : *CommentsArray)
				{
					if (CommentValue.IsValid() && CommentValue->Type == EJson::Object)
					{
						Comments.Add(CommentValue->AsObject());
					}
				}
			}
		}
	}
    
	// Use your existing pattern but with comments included
	FString HTMLContent = GetTaskDescriptionWithCommentsHTML(CurrentTaskDescription, Comments, TaskKey);
	DescriptionBrowser->LoadString(HTMLContent, TEXT("data:text/html"));
}

FString FTestPluginModule::ConvertJiraMarkupToHTML(const FString& JiraContent)
{
	FString HTMLContent = JiraContent;
	
	// Handle Jira image syntax: !filename|attributes!
	// Example: !image.png|width=1024,height=1024,alt="description"!
	FRegexPattern ImagePattern(TEXT("!([^|!]+)\\|([^!]*)!"));
	FRegexMatcher ImageMatcher(ImagePattern, HTMLContent);
	
	while (ImageMatcher.FindNext())
	{
		FString FullMatch = ImageMatcher.GetCaptureGroup(0);
		FString FileName = ImageMatcher.GetCaptureGroup(1);
		FString Attributes = ImageMatcher.GetCaptureGroup(2);
		
		// Parse attributes
		FString Width = TEXT("auto");
		FString Height = TEXT("auto");
		FString Alt = FileName;
		
		// Parse width
		FRegexPattern WidthPattern(TEXT("width=(\\d+)"));
		FRegexMatcher WidthMatcher(WidthPattern, Attributes);
		if (WidthMatcher.FindNext())
		{
			Width = WidthMatcher.GetCaptureGroup(1) + TEXT("px");
		}
		
		// Parse height  
		FRegexPattern HeightPattern(TEXT("height=(\\d+)"));
		FRegexMatcher HeightMatcher(HeightPattern, Attributes);
		if (HeightMatcher.FindNext())
		{
			Height = HeightMatcher.GetCaptureGroup(1) + TEXT("px");
		}
		
		// Parse alt text
		FRegexPattern AltPattern(TEXT("alt=\"([^\"]+)\""));
		FRegexMatcher AltMatcher(AltPattern, Attributes);
		if (AltMatcher.FindNext())
		{
			Alt = AltMatcher.GetCaptureGroup(1);
		}
		
		// Construct the image URL - Jira attachment URL format
		FString ImageUrl;
		if (ApiClient.IsValid() && ApiClient->IsConnected())
		{
			// For Jira Cloud: https://yourinstance.atlassian.net/rest/api/3/attachment/content/{attachmentId}
			// For now, we'll construct a generic attachment URL - you might need to adjust this
			ImageUrl = FString::Printf(TEXT("%s/secure/attachment/%s"), *ApiClient->GetServerUrl(), *FileName);
		}
		else
		{
			ImageUrl = FileName; // Fallback
		}
		
		// Create HTML img tag
		FString ImgTag = FString::Printf(
			TEXT("<img src=\"%s\" alt=\"%s\" style=\"max-width: %s; max-height: %s; width: auto; height: auto; border-radius: 4px; margin: 10px 0;\" />"),
			*ImageUrl, *Alt, *Width, *Height
		);
		
		// Replace the Jira markup with HTML
		HTMLContent = HTMLContent.Replace(*FullMatch, *ImgTag);
		
		UE_LOG(LogTemp, Warning, TEXT("Converted Jira image: %s -> %s"), *FullMatch, *ImgTag);
	}
	
	// Handle simple Jira image syntax: !filename!
	FRegexPattern SimpleImagePattern(TEXT("!([^!]+)!"));
	FRegexMatcher SimpleImageMatcher(SimpleImagePattern, HTMLContent);
	
	while (SimpleImageMatcher.FindNext())
	{
		FString FullMatch = SimpleImageMatcher.GetCaptureGroup(0);
		FString FileName = SimpleImageMatcher.GetCaptureGroup(1);
		
		// Skip if it's not likely an image file
		if (!FileName.EndsWith(TEXT(".png")) && !FileName.EndsWith(TEXT(".jpg")) && 
			!FileName.EndsWith(TEXT(".jpeg")) && !FileName.EndsWith(TEXT(".gif")) && 
			!FileName.EndsWith(TEXT(".webp")) && !FileName.EndsWith(TEXT(".bmp")))
		{
			continue;
		}
		
		FString ImageUrl;
		if (ApiClient.IsValid() && ApiClient->IsConnected())
		{
			ImageUrl = FString::Printf(TEXT("%s/secure/attachment/%s"), *ApiClient->GetServerUrl(), *FileName);
		}
		else
		{
			ImageUrl = FileName;
		}
		
		FString ImgTag = FString::Printf(
			TEXT("<img src=\"%s\" alt=\"%s\" style=\"max-width: 100%%; height: auto; border-radius: 4px; margin: 10px 0;\" />"),
			*ImageUrl, *FileName
		);
		
		HTMLContent = HTMLContent.Replace(*FullMatch, *ImgTag);
		UE_LOG(LogTemp, Warning, TEXT("Converted simple Jira image: %s -> %s"), *FullMatch, *ImgTag);
	}
	
	// Convert other Jira markup to HTML
	// Bold: *text* -> <strong>text</strong>
	HTMLContent = HTMLContent.Replace(TEXT("*"), TEXT("<strong>"), ESearchCase::IgnoreCase);
	
	// Lists: * item -> <li>item</li>
	HTMLContent = HTMLContent.Replace(TEXT("\n* "), TEXT("\n<li>"));
	
	// Line breaks
	HTMLContent = HTMLContent.Replace(TEXT("\n"), TEXT("<br>"));
	
	return HTMLContent;
}

FString FTestPluginModule::FormatCommentsAsHTML(const TArray<TSharedPtr<FJsonObject>>& Comments)
{
	if (Comments.Num() == 0)
	{
		return TEXT("<div class='no-comments'>No comments</div>");
	}
    
	FString CommentsHTML = TEXT("<div class='comments-section'>");
	CommentsHTML += FString::Printf(TEXT("<h3>Comments (%d)</h3>"), Comments.Num());
    
	for (const TSharedPtr<FJsonObject>& Comment : Comments)
	{
		CommentsHTML += FormatSingleComment(Comment);
	}
    
	CommentsHTML += TEXT("</div>");
	return CommentsHTML;
}

FString FTestPluginModule::FormatSingleComment(const TSharedPtr<FJsonObject>& Comment)
{
	 if (!Comment.IsValid())
    {
        return TEXT("");
    }
    
    // Extract comment body - handle ADF format
    FString Body;
    
    if (Comment->HasField("body"))
    {
        auto BodyField = Comment->TryGetField("body");
        if (BodyField.IsValid() && BodyField->Type == EJson::Object)
        {
            auto BodyObj = BodyField->AsObject();
            
            // Extract text from ADF format
            const TArray<TSharedPtr<FJsonValue>>* ContentArray;
            if (BodyObj->TryGetArrayField(TEXT("content"), ContentArray))
            {
                for (const auto& ContentItem : *ContentArray)
                {
                    if (ContentItem.IsValid() && ContentItem->Type == EJson::Object)
                    {
                        auto ContentObj = ContentItem->AsObject();
                        FString Type = ContentObj->GetStringField("type");
                        
                        if (Type == TEXT("paragraph"))
                        {
                            // Extract text from paragraph content
                            const TArray<TSharedPtr<FJsonValue>>* ParaContentArray;
                            if (ContentObj->TryGetArrayField(TEXT("content"), ParaContentArray))
                            {
                                for (const auto& TextItem : *ParaContentArray)
                                {
                                    if (TextItem.IsValid() && TextItem->Type == EJson::Object)
                                    {
                                        auto TextObj = TextItem->AsObject();
                                        FString TextType = TextObj->GetStringField("type");
                                        
                                        if (TextType == TEXT("text"))
                                        {
                                            Body += TextObj->GetStringField("text");
                                        }
                                        else if (TextType == TEXT("mention"))
                                        {
                                            // Extract mention text
                                            const TSharedPtr<FJsonObject>* AttrsObj;
                                            if (TextObj->TryGetObjectField("attrs", AttrsObj) && AttrsObj->IsValid())
                                            {
                                                Body += (*AttrsObj)->GetStringField("text");
                                            }
                                        }
                                    }
                                }
                            }
                            Body += TEXT(" "); // Add space after paragraph
                        }
                    }
                }
            }
        }
    }
    
    // Fallback if body is empty
    if (Body.IsEmpty())
    {
        Body = TEXT("(Could not parse comment)");
    }
    
    FString Created = Comment->GetStringField("created");
    FString Updated = Comment->GetStringField("updated");
    
    // Author info
    FString AuthorName = TEXT("Unknown");
    const TSharedPtr<FJsonObject>* AuthorObject;
    if (Comment->TryGetObjectField("author", AuthorObject) && AuthorObject->IsValid())
    {
        AuthorName = (*AuthorObject)->GetStringField("displayName");
    }
    
    // Format timestamp
    FString FormattedDate = Created.Left(10);
    if (Created != Updated)
    {
        FormattedDate += TEXT(" (edited)");
    }
    
    // Convert Jira markup to basic HTML
    FString FormattedBody = ConvertJiraMarkupToHTML(Body);
    
    return FString::Printf(TEXT(
        "<div class='comment'>"
        "<div class='comment-header'>"
        "<span class='comment-author'>%s</span>"
        "<span class='comment-date'>%s</span>"
        "</div>"
        "<div class='comment-body'>%s</div>"
        "</div>"
    ), *AuthorName, *FormattedDate, *FormattedBody);
}

FString FTestPluginModule::GetTaskDescriptionWithCommentsHTML(const FString& Description, const TArray<TSharedPtr<FJsonObject>>& Comments, const FString& TaskKey)
{
    FString ConvertedDescription = ConvertJiraMarkupToHTML(Description);
    FString CommentsHTML = FormatCommentsAsHTML(Comments);
    
    return FString::Printf(TEXT(
        "<!DOCTYPE html>"
        "<html>"
        "<head>"
        "<style>"
        "body {"
        "    background-color: #2d2d30;"
        "    color: #cccccc;"
        "    font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;"
        "    font-size: 13px;"
        "    margin: 0;"
        "    padding: 15px;"
        "    line-height: 1.5;"
        "}"
        "h1, h2, h3 {"
        "    color: #ffffff;"
        "    margin-top: 0;"
        "}"
        ".task-header {"
        "    border-bottom: 1px solid #555;"
        "    padding-bottom: 10px;"
        "    margin-bottom: 15px;"
        "}"
        ".task-key {"
        "    color: #4CAF50;"
        "    font-weight: bold;"
        "}"
        ".description {"
        "    margin-bottom: 30px;"
        "}"
        ".comments-section {"
        "    border-top: 1px solid #555;"
        "    padding-top: 20px;"
        "}"
        ".comments-section h3 {"
        "    color: #ffffff;"
        "    margin-bottom: 15px;"
        "    font-size: 14px;"
        "}"
        ".comment {"
        "    background-color: #383838;"
        "    border-left: 3px solid #4CAF50;"
        "    margin-bottom: 15px;"
        "    padding: 12px;"
        "    border-radius: 4px;"
        "}"
        ".comment-header {"
        "    display: flex;"
        "    justify-content: space-between;"
        "    margin-bottom: 8px;"
        "    font-size: 11px;"
        "}"
        ".comment-author {"
        "    color: #4CAF50;"
        "    font-weight: bold;"
        "}"
        ".comment-date {"
        "    color: #999;"
        "}"
        ".comment-body {"
        "    color: #dddddd;"
        "}"
        ".no-comments {"
        "    color: #999;"
        "    font-style: italic;"
        "    text-align: center;"
        "    padding: 20px;"
        "}"
        "</style>"
        "</head>"
        "<body>"
        "<div class='task-header'>"
        "<span class='task-key'>%s</span>"
        "</div>"
        "<div class='description'>"
        "%s"
        "</div>"
        "%s"
        "</body>"
        "</html>"
    ), *TaskKey, *ConvertedDescription, *CommentsHTML);
}

FString FTestPluginModule::GetTaskDescriptionHTML(const FString& Description, const FString& TaskKey)
{
	FString ConvertedDescription = ConvertJiraMarkupToHTML(Description);
	
	return FString::Printf(TEXT(
		"<!DOCTYPE html>"
		"<html>"
		"<head>"
		"<style>"
		"body {"
		"    background-color: #2d2d30;"
		"    color: #cccccc;"
		"    font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;"
		"    font-size: 13px;"
		"    margin: 0;"
		"    padding: 15px;"
		"    line-height: 1.5;"
		"}"
		"h1, h2, h3 {"
		"    color: #ffffff;"
		"    margin-top: 0;"
		"}"
		"a {"
		"    color: #4CAF50;"
		"    text-decoration: none;"
		"}"
		"a:hover {"
		"    text-decoration: underline;"
		"}"
		"img {"
		"    max-width: 100%%;"
		"    height: auto;"
		"    border-radius: 4px;"
		"    margin: 10px 0;"
		"}"
		"ul, ol {"
		"    padding-left: 20px;"
		"}"
		"li {"
		"    margin: 5px 0;"
		"}"
		".task-header {"
		"    border-bottom: 1px solid #555;"
		"    padding-bottom: 10px;"
		"    margin-bottom: 15px;"
		"}"
		".task-key {"
		"    color: #4CAF50;"
		"    font-weight: bold;"
		"}"
		"pre {"
		"    background-color: #1e1e1e;"
		"    border: 1px solid #555;"
		"    border-radius: 4px;"
		"    padding: 10px;"
		"    overflow-x: auto;"
		"}"
		"code {"
		"    font-family: 'Courier New', monospace;"
		"    color: #f8f8f2;"
		"}"
		"</style>"
		"</head>"
		"<body>"
		"<div class='task-header'>"
		"<span class='task-key'>%s</span>"
		"</div>"
		"<div class='description'>"
		"%s"
		"</div>"
		"</body>"
		"</html>"
	), *TaskKey, *ConvertedDescription);
}

// Time Tracking Callbacks

void FTestPluginModule::OnTimeExpired(const FString& IssueKey)
{
	ShowTimeExpiredDialog(IssueKey);
}

void FTestPluginModule::ShowTimeExpiredDialog(const FString& IssueKey)
{
	if (!TimeManager.IsValid())
	{
		return;
	}
	
	// Create time expired dialog
	TSharedPtr<SWindow> NotificationWindow = SNew(SWindow)
		.Title(LOCTEXT("TimeExpiredTitle", "Time Estimate Exceeded"))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(450, 250))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	double ElapsedTime = TimeManager->GetElapsedTime(IssueKey);
	double EstimatedTime = TimeManager->GetEstimateInSeconds(IssueKey);
	double OverTime = ElapsedTime - EstimatedTime;
	
	FString OverTimeText = FTimeTrackingManager::FormatSecondsToHumanTime(OverTime);

	TSharedRef<SWidget> NotificationContent = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 20, 20, 15)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 15, 0)
			[
				SNew(STextBlock)
				.Text(FText::FromString(TEXT("⚠️")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 24))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("TimeExpiredHeader", "Time Estimate Exceeded!"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
					.ColorAndOpacity(FLinearColor(1.0f, 0.6f, 0.0f, 1.0f)) // Orange warning color
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0, 5, 0, 0)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("Task: %s"), *IssueKey)))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(FLinearColor::Gray)
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 15)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(
				TEXT("You've been working on this task for %s longer than estimated.\n\nWhat would you like to do?"), 
				*OverTimeText)))
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSpacer)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("ContinueWorkingButton", "Keep Working"))
				.OnClicked_Lambda([NotificationWindow]() -> FReply {
					if (NotificationWindow.IsValid())
					{
						NotificationWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("ReestimateTaskButton", "Re-estimate"))
				.OnClicked_Lambda([this, IssueKey, NotificationWindow]() -> FReply {
					if (NotificationWindow.IsValid())
					{
						NotificationWindow->RequestDestroyWindow();
					}
					ShowReestimateDialog(IssueKey);
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("MarkCompleteButton", "Mark Complete"))
				.OnClicked_Lambda([this, IssueKey, NotificationWindow]() -> FReply {
					if (NotificationWindow.IsValid())
					{
						NotificationWindow->RequestDestroyWindow();
					}
					if (TaskManager.IsValid())
					{
						TaskManager->MarkTaskAsComplete(IssueKey);
					}
					return FReply::Handled();
				})
			]
		];

	NotificationWindow->SetContent(NotificationContent);
	
	TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddModalWindow(NotificationWindow.ToSharedRef(), ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(NotificationWindow.ToSharedRef());
	}
}

void FTestPluginModule::ShowEstimateDialog(const FString& IssueKey)
{
	// Create estimate input dialog
	TSharedPtr<SWindow> EstimateWindow = SNew(SWindow)
		.Title(FText::FromString(FString::Printf(TEXT("Set Estimate for %s"), *IssueKey)))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(400, 200))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedPtr<SEditableTextBox> EstimateInputBox;
	
	TSharedRef<SWidget> EstimateContent = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 20, 20, 10)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("Enter original estimate for: %s"), *IssueKey)))
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 10)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("EstimateFormatLabel", "Format: 2h, 30m, 1d, 2.5h"))
			.Font(FCoreStyle::GetDefaultFontStyle("Italic", 9))
			.ColorAndOpacity(FLinearColor::Gray)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 20)
		[
			SAssignNew(EstimateInputBox, SEditableTextBox)
			.HintText(LOCTEXT("EstimateHint", "e.g. 4h"))
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSpacer)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 20)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SSpacer)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelButton", "Cancel"))
				.OnClicked_Lambda([EstimateWindow]() -> FReply {
					if (EstimateWindow.IsValid())
					{
						EstimateWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("SetEstimateConfirm", "Set Estimate"))
				.OnClicked_Lambda([this, IssueKey, EstimateInputBox, EstimateWindow]() -> FReply {
					if (EstimateInputBox.IsValid() && TaskManager.IsValid())
					{
						FString EstimateText = EstimateInputBox->GetText().ToString().TrimStartAndEnd();
						if (!EstimateText.IsEmpty())
						{
							TaskManager->SetTaskEstimate(IssueKey, EstimateText);
							if (EstimateWindow.IsValid())
							{
								EstimateWindow->RequestDestroyWindow();
							}
						}
					}
					return FReply::Handled();
				})
			]
		];

	EstimateWindow->SetContent(EstimateContent);
	
	TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddModalWindow(EstimateWindow.ToSharedRef(), ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(EstimateWindow.ToSharedRef());
	}
}

void FTestPluginModule::ShowReestimateDialog(const FString& IssueKey)
{
	if (!TimeManager.IsValid())
	{
		return;
	}
	
	// Create reestimate dialog
	TSharedPtr<SWindow> ReestimateWindow = SNew(SWindow)
		.Title(FText::FromString(FString::Printf(TEXT("Re-estimate Task %s"), *IssueKey)))
		.SizingRule(ESizingRule::UserSized)
		.ClientSize(FVector2D(500, 280))
		.SupportsMaximize(false)
		.SupportsMinimize(false);

	TSharedPtr<SEditableTextBox> NewEstimateInputBox;
	
	FString CurrentEstimate = TimeManager->GetEstimate(IssueKey);
	double ElapsedTime = TimeManager->GetElapsedTime(IssueKey);
	FString ElapsedTimeText = FTimeTrackingManager::FormatSecondsToHumanTime(ElapsedTime);
	
	TSharedRef<SWidget> ReestimateContent = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 20, 20, 15)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("Re-estimate task: %s"), *IssueKey)))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 10)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CurrentEstimateLabel", "Current Estimate:"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(CurrentEstimate))
					.ColorAndOpacity(FLinearColor::Green)
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(0.5f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("TimeSpentLabel", "Time Already Spent:"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(ElapsedTimeText))
					.ColorAndOpacity(FLinearColor::Yellow)
				]
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 20)
		[
			SAssignNew(NewEstimateInputBox, SEditableTextBox)
			.HintText(LOCTEXT("NewEstimateHint", "e.g. 6h"))
			.Text(FText::FromString(CurrentEstimate)) // Pre-fill with current estimate
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SSpacer)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(20, 0, 20, 20)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			[
				SNew(SSpacer)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 10, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelReestimate", "Cancel"))
				.OnClicked_Lambda([ReestimateWindow]() -> FReply {
					if (ReestimateWindow.IsValid())
					{
						ReestimateWindow->RequestDestroyWindow();
					}
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("UpdateEstimateButton", "Update Estimate"))
				.OnClicked_Lambda([this, IssueKey, NewEstimateInputBox, ReestimateWindow]() -> FReply {
					if (NewEstimateInputBox.IsValid() && TaskManager.IsValid())
					{
						FString NewEstimateText = NewEstimateInputBox->GetText().ToString().TrimStartAndEnd();
						if (!NewEstimateText.IsEmpty())
						{
							TaskManager->ReestimateTask(IssueKey, NewEstimateText);
							
							// Force a UI refresh to update the progress bar
							RefreshCurrentTab();
							
							if (ReestimateWindow.IsValid())
							{
								ReestimateWindow->RequestDestroyWindow();
							}
						}
					}
					return FReply::Handled();
				})
			]
		];

	ReestimateWindow->SetContent(ReestimateContent);
	
	TSharedPtr<SWindow> ParentWindow = FGlobalTabmanager::Get()->GetRootWindow();
	if (ParentWindow.IsValid())
	{
		FSlateApplication::Get().AddModalWindow(ReestimateWindow.ToSharedRef(), ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(ReestimateWindow.ToSharedRef());
	}
}

// Progress Bar Integration

TOptional<float> FTestPluginModule::GetTimeProgressPercent() const
{
	if (TimeManager.IsValid() && TimeManager->IsTracking())
	{
		return TOptional<float>(TimeManager->GetProgressPercent(TimeManager->GetActiveTask()));
	}
	return TOptional<float>(0.0f);
}

FSlateColor FTestPluginModule::GetTimeProgressColor() const
{
	if (TimeManager.IsValid() && TimeManager->IsTracking())
	{
		FLinearColor Color = TimeManager->GetProgressColor(TimeManager->GetActiveTask());
		return FSlateColor(Color);
	}
	return FSlateColor(FLinearColor(0.3f, 0.3f, 0.3f, 0.5f)); // Inactive gray
}

// UI Utility Methods

void FTestPluginModule::UpdateUI()
{
	// Force UI refresh if needed
	RefreshCurrentTab();
}

void FTestPluginModule::ClearTaskDisplay()
{
	if (CurrentTasksBox.IsValid())
	{
		CurrentTasksBox->ClearChildren();
		CurrentTasksBox->AddSlot()
		.AutoHeight()
		.Padding(10)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("LoadingTasks", "Loading tasks..."))
		];
	}
}

void FTestPluginModule::ShowTasksInUI(const TArray<TSharedPtr<FJsonObject>>& Tasks)
{
	if (!CurrentTasksBox.IsValid() || !TaskManager.IsValid())
	{
		return;
	}

	CurrentTasksBox->ClearChildren();

	if (Tasks.Num() == 0)
	{
		FString TabName;
		switch (CurrentActiveTab)
		{
			case EActiveTab::CurrentSprint: TabName = TEXT("Current Sprint"); break;
			case EActiveTab::Backlog: TabName = TEXT("Backlog"); break;
			case EActiveTab::Completed: TabName = TEXT("Completed"); break;
		}
		
		CurrentTasksBox->AddSlot()
		.AutoHeight()
		.Padding(10)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("%s - No tasks found"), *TabName)))
		];
	}
	else
	{
		// Add header
		FString TabName;
		switch (CurrentActiveTab)
		{
			case EActiveTab::CurrentSprint: TabName = TEXT("Current Sprint"); break;
			case EActiveTab::Backlog: TabName = TEXT("Backlog"); break;
			case EActiveTab::Completed: TabName = TEXT("Recently Completed"); break;
		}
		
		CurrentTasksBox->AddSlot()
		.AutoHeight()
		.Padding(10, 5)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FString::Printf(TEXT("%s (%d tasks)"), *TabName, Tasks.Num())))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
		];

		// Add each task using the task manager
		for (const TSharedPtr<FJsonObject>& TaskObject : Tasks)
		{
			if (TaskObject.IsValid())
			{
				// Convert JSON to FJiraTask and create widget
				FJiraTask Task = FJiraTask::FromJson(TaskObject);
				if (Task.IsValid())
				{
					CurrentTasksBox->AddSlot()
					.AutoHeight()
					.Padding(5, 2)
					[
						CreateClickableTaskWidget(Task)
					];
				}
			}
		}
		// Add tasks to notification tracking
		if (NotificationManager.IsValid())
		{
			for (const TSharedPtr<FJsonObject>& TaskObject : Tasks)
			{
				if (TaskObject.IsValid())
				{
					FString TaskKey = TaskObject->GetStringField("key");
					if (!TaskKey.IsEmpty())
					{
						NotificationManager->AddTrackedTask(TaskKey);
					}
				}
			}
        
			UE_LOG(LogTemp, Warning, TEXT("Added %d tasks to PM notification tracking"), Tasks.Num());
		}
	}
}

// Create clickable task widget that triggers selection
TSharedRef<SWidget> FTestPluginModule::CreateClickableTaskWidget(const FJiraTask& Task)
{
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "FlatButton")
		.OnClicked_Lambda([this, Task]() -> FReply {
			OnTaskSelected(Task.IssueKey);
			return FReply::Handled();
		})
		[
			TaskManager->CreateTaskWidget(Task)
		];
}

void FTestPluginModule::SetupNotificationCallbacks()
{
   if (!NotificationManager.IsValid())
{
    return;
}

// Replace both separate callbacks with one combined callback
NotificationManager->SetTaskAndCommentCheckCallback([this](const FString& TaskId, TFunction<void(bool, const FString&, const FString&, const TArray<FString>&, const FString&, const FString&)> ResultCallback)
{
    // Check connection state first
    if (!ApiClient.IsValid() || !ApiClient->IsConnected() || CurrentState != EPluginState::Connected)
    {
        UE_LOG(LogTemp, Warning, TEXT("Combined notification callback called but not connected - blocking request"));
        ResultCallback(false, TEXT(""), TEXT(""), TArray<FString>(), TEXT(""), TEXT(""));
        return;
    }
    
    // Single API call to get both task details and comments
    ApiClient->GetTaskComments(TaskId, FOnJiraRequestComplete::CreateLambda([this, TaskId, ResultCallback](bool bSuccess, const FString& Response)
    {
        if (!bSuccess)
        {
            ResultCallback(false, TEXT(""), TEXT(""), TArray<FString>(), TEXT(""), TEXT(""));
            return;
        }
        
        // Parse comment IDs and get the latest comment info (your existing logic)
        TArray<FString> CommentIds;
        FString LatestAuthor = TEXT("Someone");
        FString LatestCommentText = TEXT("New comment");
        
        TSharedPtr<FJsonObject> JsonObject;
        TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response);
        
        if (FJsonSerializer::Deserialize(Reader, JsonObject) && JsonObject.IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* CommentsArray;
            if (JsonObject->TryGetArrayField(TEXT("comments"), CommentsArray))
            {
                for (const TSharedPtr<FJsonValue>& CommentValue : *CommentsArray)
                {
                    if (CommentValue.IsValid() && CommentValue->Type == EJson::Object)
                    {
                        auto CommentObject = CommentValue->AsObject();
                        FString CommentId = CommentObject->GetStringField("id");
                        if (!CommentId.IsEmpty())
                        {
                            CommentIds.Add(CommentId);
                            
                            // If this is the last comment, extract author and text
                            if (CommentIds.Num() == CommentsArray->Num())
                            {
                                // Get author
                                const TSharedPtr<FJsonObject>* AuthorObject;
                                if (CommentObject->TryGetObjectField("author", AuthorObject) && AuthorObject->IsValid())
                                {
                                    LatestAuthor = (*AuthorObject)->GetStringField("displayName");
                                }
                                
                                // Get comment text from ADF format (your existing logic)
                                if (CommentObject->HasField("body"))
                                {
                                    auto BodyField = CommentObject->TryGetField("body");
                                    if (BodyField.IsValid() && BodyField->Type == EJson::Object)
                                    {
                                        auto BodyObj = BodyField->AsObject();
                                        
                                        const TArray<TSharedPtr<FJsonValue>>* ContentArray;
                                        if (BodyObj->TryGetArrayField(TEXT("content"), ContentArray))
                                        {
                                            FString ExtractedText;
                                            for (const auto& ContentItem : *ContentArray)
                                            {
                                                if (ContentItem.IsValid() && ContentItem->Type == EJson::Object)
                                                {
                                                    auto ContentObj = ContentItem->AsObject();
                                                    FString Type = ContentObj->GetStringField("type");
                                                    
                                                    if (Type == TEXT("paragraph"))
                                                    {
                                                        const TArray<TSharedPtr<FJsonValue>>* ParaContentArray;
                                                        if (ContentObj->TryGetArrayField(TEXT("content"), ParaContentArray))
                                                        {
                                                            for (const auto& TextItem : *ParaContentArray)
                                                            {
                                                                if (TextItem.IsValid() && TextItem->Type == EJson::Object)
                                                                {
                                                                    auto TextObj = TextItem->AsObject();
                                                                    FString TextType = TextObj->GetStringField("type");
                                                                    
                                                                    if (TextType == TEXT("text"))
                                                                    {
                                                                        ExtractedText += TextObj->GetStringField("text");
                                                                    }
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                            
                                            if (!ExtractedText.IsEmpty())
                                            {
                                                LatestCommentText = ExtractedText;
                                                if (LatestCommentText.Len() > 60)
                                                {
                                                    LatestCommentText = LatestCommentText.Left(57) + TEXT("...");
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        
        // For now, we'll get assignment info in a separate call
        // TODO: Later optimize to use single expanded API call
        ApiClient->GetTaskDetails(TaskId, FOnTaskDetailsLoaded::CreateLambda([TaskId, ResultCallback, CommentIds, LatestAuthor, LatestCommentText](const FString& TaskKey, const FString& Description)
        {
            // For now, we don't have assignment info easily, so pass empty strings
            // You can add assignment parsing later if needed
            FString AssigneeEmail = TEXT(""); // TODO: Parse assignee from task details
            FString TaskSummary = Description.Left(100); // Use description as summary for now
            
            ResultCallback(true, AssigneeEmail, TaskSummary, CommentIds, LatestAuthor, LatestCommentText);
        }));
    }));
});
}

void FTestPluginModule::OnNotificationAction(const FString& TaskId, const FString& ActionName)
{
	UE_LOG(LogTemp, Warning, TEXT("Notification action: %s on task %s"), *ActionName, *TaskId);
    
	if (ActionName == TEXT("ViewTask"))
	{
		// Just open the tab and select the task
		FGlobalTabmanager::Get()->TryInvokeTab(TestPluginTabName);
        
		// Use a longer delay to be safe
		UWorld* World = nullptr;
		if (GEngine && GEngine->GetWorldContexts().Num() > 0)
		{
			World = GEngine->GetWorldContexts()[0].World();
		}
        
		if (World)
		{
			FTimerHandle DelayTimer;
			World->GetTimerManager().SetTimer(DelayTimer, FTimerDelegate::CreateLambda([this, TaskId]()
			{
				OnTaskSelected(TaskId);
				UE_LOG(LogTemp, Warning, TEXT("Selected task %s from notification"), *TaskId);
			}), 0.5f, false); // Longer delay
		}
		else
		{
			OnTaskSelected(TaskId);
		}
	}
}
#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FTestPluginModule, TestPlugin)