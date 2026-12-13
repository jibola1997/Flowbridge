# FlowBridge: Jira for Unreal Engine

An Unreal Engine 5 editor plugin that brings your Jira tasks into the engine, so you don't have to switch to a browser.

Written in C++ with Unreal's Slate UI and HTTP/JSON modules, using the Jira Cloud REST API.

## Features

- See your assigned tasks, the current sprint, the backlog and priorities in an editor tab
- Set an estimate on a task, and get a countdown progress bar when it moves to In Progress
- Read full task descriptions, with images and links, inside the editor

## Setup

1. Copy `Plugins/TestPlugin` into your project's `Plugins` folder and build the project.
2. Open the plugin tab in the editor.
3. Enter your Jira site URL, email and Jira API token.

No credentials are stored in this repo.
