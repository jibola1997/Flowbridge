#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"

DECLARE_DELEGATE_OneParam(FOnTimeExpired, const FString& /* IssueKey */);

/**
 * Manages all time tracking functionality
 * Handles estimates, progress calculation, time logging, and notifications
 */
class TESTPLUGIN_API FTimeTrackingManager
{
public:
    FTimeTrackingManager();
    ~FTimeTrackingManager();

    // Time tracking control
    void StartTracking(const FString& IssueKey);
    void StopTracking(const FString& IssueKey);
    bool IsTracking() const { return bIsTrackingTime; }
    const FString& GetActiveTask() const { return ActiveTaskKey; }
    
    // Progress calculation
    float GetProgressPercent(const FString& IssueKey) const;
    FLinearColor GetProgressColor(const FString& IssueKey) const;
    double GetElapsedTime(const FString& IssueKey) const;
    double GetTotalElapsedTime(const FString& IssueKey) const; // Including adjustments
    
    // Estimate management
    void SetOriginalEstimate(const FString& IssueKey, const FString& EstimateString);
    void UpdateEstimate(const FString& IssueKey, const FString& NewEstimateString);
    FString GetEstimate(const FString& IssueKey) const;
    double GetEstimateInSeconds(const FString& IssueKey) const;
    bool HasEstimate(const FString& IssueKey) const;
    
    // Re-estimation with time adjustment
    void PerformReestimate(const FString& IssueKey, const FString& NewEstimateString);
    
    // Time formatting utilities
    static FString FormatSecondsToJiraTime(double Seconds);
    static FString FormatSecondsToHumanTime(double Seconds);
    static int32 ParseEstimateToSeconds(const FString& EstimateString);
    
    // Notification system
    void SetTimeExpiredCallback(FOnTimeExpired InCallback) { OnTimeExpired = InCallback; }
    void EnableAutoTimeTracking(bool bEnable) { bAutoTimeTrackingEnabled = bEnable; }
    bool IsAutoTimeTrackingEnabled() const { return bAutoTimeTrackingEnabled; }
    
    // Settings
    void SetMinimumLogTime(double Seconds) { MinimumLogTimeSeconds = Seconds; }
    double GetMinimumLogTime() const { return MinimumLogTimeSeconds; }

private:
    // Tracking state
    bool bIsTrackingTime;
    bool bAutoTimeTrackingEnabled;
    bool bTimeExpiredNotificationShown;
    FString ActiveTaskKey;
    double TaskStartTime;
    double MinimumLogTimeSeconds;
    
    // Data storage
    TMap<FString, FString> TaskEstimates;
    TMap<FString, double> TaskTimeAdjustments; // For re-estimation tracking
    
    // Callbacks
    FOnTimeExpired OnTimeExpired;
    
    // Internal helpers
    void CheckForTimeExpiration(const FString& IssueKey);
    void ResetNotificationFlag() { bTimeExpiredNotificationShown = false; }
    
    // Progress calculation helpers
    float CalculateProgressPercent(double ElapsedTime, double EstimatedTime) const;
    FLinearColor CalculateProgressColor(float Percent) const;
};