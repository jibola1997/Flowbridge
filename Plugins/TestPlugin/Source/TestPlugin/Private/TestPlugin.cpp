#include "TestPlugin.h"
#include "TestPluginStyle.h"
#include "TestPluginCommands.h"
#include "JiraApiClient.h"
#include "TimeTrackingManager.h"
#include "JiraTaskManager.h"

#include "SlateBasics.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "SWebBrowser.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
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
}

void FTestPluginModule::ShutdownModule()
{
	// Cleanup
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	
	FTestPluginStyle::Shutdown();
	FTestPluginCommands::Unregister();
	
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TestPluginTabName);
	
	// Reset managers
	TaskManager.Reset();
	TimeManager.Reset();
	ApiClient.Reset();
}

TSharedRef<SDockTab> FTestPluginModule::OnSpawnPluginTab(const FSpawnTabArgs& SpawnTabArgs)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SAssignNew(MainContentBox, SVerticalBox)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				CreateLoginInterface()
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
            
			// Header
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0, 0, 0, 10)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("TaskDetailsHeader", "Task Details"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
			]
            
			// Browser widget with different initialization
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(DescriptionBrowser, SWebBrowser)
				.InitialURL(TEXT(""))  // Start with empty URL
				.ShowControls(false)
				.ShowAddressBar(false)
				.ShowErrorMessage(true)
				.SupportsTransparency(false)  // Try without transparency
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
}

// Connection Handling

FReply FTestPluginModule::OnConnectClicked()
{
	if (!ApiClient.IsValid())
	{
		return FReply::Handled();
	}
	
	FString ServerUrl = ServerUrlTextBox->GetText().ToString();
	FString Email = EmailTextBox->GetText().ToString();
	FString Token = TokenTextBox->GetText().ToString();
	
	if (ServerUrl.IsEmpty() || Email.IsEmpty() || Token.IsEmpty())
	{
		StatusTextBlock->SetText(LOCTEXT("StatusError", "Status: Please fill in all fields"));
		return FReply::Handled();
	}
	
	StatusTextBlock->SetText(LOCTEXT("StatusTesting", "Status: Testing connection..."));
	
	// Try to connect
	bool bConnected = ApiClient->Connect(ServerUrl, Email, Token);
	OnConnectionResult(bConnected, bConnected ? TEXT("Connected") : TEXT("Failed"));
	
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

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FTestPluginModule, TestPlugin)