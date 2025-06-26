#include "TimeTrackingManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/DateTime.h"

FTimeTrackingManager::FTimeTrackingManager()
    : bIsTrackingTime(false)
    , bAutoTimeTrackingEnabled(true)
    , bTimeExpiredNotificationShown(false)
    , TaskStartTime(0.0)
    , MinimumLogTimeSeconds(30.0)
{
}

FTimeTrackingManager::~FTimeTrackingManager()
{
    if (bIsTrackingTime)
    {
        StopTracking(ActiveTaskKey);
    }
}

void FTimeTrackingManager::StartTracking(const FString& IssueKey)
{
    if (bIsTrackingTime && ActiveTaskKey != IssueKey)
    {
        // Stop tracking previous task
        StopTracking(ActiveTaskKey);
    }
    
    ActiveTaskKey = IssueKey;
    TaskStartTime = FPlatformTime::Seconds();
    bIsTrackingTime = true;
    bTimeExpiredNotificationShown = false; // Reset notification flag
    
    UE_LOG(LogTemp, Warning, TEXT("Started time tracking for %s"), *IssueKey);
}

void FTimeTrackingManager::StopTracking(const FString& IssueKey)
{
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        double ElapsedTime = FPlatformTime::Seconds() - TaskStartTime;
        
        // Add any previous time adjustments from re-estimation
        if (TaskTimeAdjustments.Contains(IssueKey))
        {
            ElapsedTime += TaskTimeAdjustments[IssueKey];
        }
        
        // Store total time for this task
        TaskTimeAdjustments.Add(IssueKey, ElapsedTime);
        
        UE_LOG(LogTemp, Warning, TEXT("Stopped time tracking for %s. Total elapsed: %.2f seconds"), *IssueKey, ElapsedTime);
        
        bIsTrackingTime = false;
        ActiveTaskKey = TEXT("");
        TaskStartTime = 0.0;
    }
}

float FTimeTrackingManager::GetProgressPercent(const FString& IssueKey) const
{
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        double ElapsedTime = GetElapsedTime(IssueKey);
        double EstimatedTime = GetEstimateInSeconds(IssueKey);
        
        if (EstimatedTime > 0)
        {
            float Percent = CalculateProgressPercent(ElapsedTime, EstimatedTime);
            
            // Check if time has expired and trigger notification
            if (Percent <= 0.0f && !bTimeExpiredNotificationShown)
            {
                // Cast away const to modify notification flag and trigger callback
                const_cast<FTimeTrackingManager*>(this)->bTimeExpiredNotificationShown = true;
                
                if (OnTimeExpired.IsBound())
                {
                    // Use a small delay to avoid calling during widget update
                    const_cast<FTimeTrackingManager*>(this)->OnTimeExpired.ExecuteIfBound(IssueKey);
                }
            }
            
            return Percent;
        }
    }
    return 0.0f;
}

FLinearColor FTimeTrackingManager::GetProgressColor(const FString& IssueKey) const
{
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        double ElapsedTime = GetElapsedTime(IssueKey);
        double EstimatedTime = GetEstimateInSeconds(IssueKey);
        
        if (EstimatedTime > 0)
        {
            float Percent = CalculateProgressPercent(ElapsedTime, EstimatedTime);
            return CalculateProgressColor(Percent);
        }
    }
    return FLinearColor(0.3f, 0.3f, 0.3f, 0.5f); // Inactive gray
}

double FTimeTrackingManager::GetElapsedTime(const FString& IssueKey) const
{
    double ElapsedTime = 0.0;
    
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        ElapsedTime = FPlatformTime::Seconds() - TaskStartTime;
    }
    
    // Add any previous time adjustments from re-estimation
    if (TaskTimeAdjustments.Contains(IssueKey))
    {
        ElapsedTime += TaskTimeAdjustments[IssueKey];
    }
    
    return ElapsedTime;
}

double FTimeTrackingManager::GetTotalElapsedTime(const FString& IssueKey) const
{
    return GetElapsedTime(IssueKey);
}

void FTimeTrackingManager::SetOriginalEstimate(const FString& IssueKey, const FString& EstimateString)
{
    TaskEstimates.Add(IssueKey, EstimateString);
    UE_LOG(LogTemp, Warning, TEXT("Set original estimate for %s: %s"), *IssueKey, *EstimateString);
}

void FTimeTrackingManager::UpdateEstimate(const FString& IssueKey, const FString& NewEstimateString)
{
    TaskEstimates.Add(IssueKey, NewEstimateString);
    UE_LOG(LogTemp, Warning, TEXT("Updated estimate for %s: %s"), *IssueKey, *NewEstimateString);
}

FString FTimeTrackingManager::GetEstimate(const FString& IssueKey) const
{
    if (TaskEstimates.Contains(IssueKey))
    {
        return TaskEstimates[IssueKey];
    }
    return TEXT("");
}

double FTimeTrackingManager::GetEstimateInSeconds(const FString& IssueKey) const
{
    FString EstimateString = GetEstimate(IssueKey);
    if (EstimateString.IsEmpty())
    {
        return 0.0;
    }
    
    return (double)ParseEstimateToSeconds(EstimateString);
}

bool FTimeTrackingManager::HasEstimate(const FString& IssueKey) const
{
    return TaskEstimates.Contains(IssueKey) && !TaskEstimates[IssueKey].IsEmpty();
}

void FTimeTrackingManager::PerformReestimate(const FString& IssueKey, const FString& NewEstimateString)
{
    // Validate the new estimate format
    int32 NewSeconds = ParseEstimateToSeconds(NewEstimateString);
    if (NewSeconds <= 0)
    {
        UE_LOG(LogTemp, Error, TEXT("Invalid new estimate format: %s"), *NewEstimateString);
        return;
    }
    
    // Calculate total elapsed time (current session + any previous adjustments)
    double TotalElapsedTime = 0.0;
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        TotalElapsedTime = FPlatformTime::Seconds() - TaskStartTime;
    }
    
    // Add any previous time from adjustments
    if (TaskTimeAdjustments.Contains(IssueKey))
    {
        TotalElapsedTime += TaskTimeAdjustments[IssueKey];
    }
    
    // Store the TOTAL elapsed time as the new baseline
    TaskTimeAdjustments.Add(IssueKey, TotalElapsedTime);
    
    // Reset the task start time to NOW so we track new time from this point
    if (bIsTrackingTime && ActiveTaskKey == IssueKey)
    {
        TaskStartTime = FPlatformTime::Seconds();
    }
    
    // Reset the notification flag
    bTimeExpiredNotificationShown = false;
    
    // Update the estimate
    UpdateEstimate(IssueKey, NewEstimateString);
    
    UE_LOG(LogTemp, Warning, TEXT("Re-estimated %s to %s. Total time spent so far: %.1fs, restarting timer"), 
        *IssueKey, *NewEstimateString, TotalElapsedTime);
}

// Static utility functions

FString FTimeTrackingManager::FormatSecondsToJiraTime(double Seconds)
{
    // Convert seconds to hours and minutes for Jira
    int32 TotalMinutes = FMath::RoundToInt(Seconds / 60.0);
    
    if (TotalMinutes < 1)
    {
        return TEXT("1m"); // Minimum 1 minute for Jira
    }
    
    int32 Hours = TotalMinutes / 60;
    int32 Minutes = TotalMinutes % 60;
    
    if (Hours > 0 && Minutes > 0)
    {
        return FString::Printf(TEXT("%dh %dm"), Hours, Minutes);
    }
    else if (Hours > 0)
    {
        return FString::Printf(TEXT("%dh"), Hours);
    }
    else
    {
        return FString::Printf(TEXT("%dm"), Minutes);
    }
}

FString FTimeTrackingManager::FormatSecondsToHumanTime(double Seconds)
{
    if (Seconds >= 3600)
    {
        return FString::Printf(TEXT("%.1f hours"), Seconds / 3600.0);
    }
    else if (Seconds >= 60)
    {
        return FString::Printf(TEXT("%.1f minutes"), Seconds / 60.0);
    }
    else
    {
        return FString::Printf(TEXT("%.0f seconds"), Seconds);
    }
}

int32 FTimeTrackingManager::ParseEstimateToSeconds(const FString& EstimateString)
{
    FString CleanString = EstimateString.ToLower().TrimStartAndEnd();
    
    // Parse common formats: "5h", "2d", "30m", "1.5h", etc.
    if (CleanString.EndsWith(TEXT("h")))
    {
        FString NumberPart = CleanString.LeftChop(1);
        float Hours = FCString::Atof(*NumberPart);
        return FMath::RoundToInt(Hours * 3600.0f);
    }
    else if (CleanString.EndsWith(TEXT("d")))
    {
        FString NumberPart = CleanString.LeftChop(1);
        float Days = FCString::Atof(*NumberPart);
        return FMath::RoundToInt(Days * 8.0f * 3600.0f); // 8 hour work day
    }
    else if (CleanString.EndsWith(TEXT("m")))
    {
        FString NumberPart = CleanString.LeftChop(1);
        float Minutes = FCString::Atof(*NumberPart);
        return FMath::RoundToInt(Minutes * 60.0f);
    }
    
    // Default: treat as hours if no suffix
    float Hours = FCString::Atof(*CleanString);
    return FMath::RoundToInt(Hours * 3600.0f);
}

// Private helper methods

float FTimeTrackingManager::CalculateProgressPercent(double ElapsedTime, double EstimatedTime) const
{
    if (EstimatedTime <= 0)
    {
        return 0.0f;
    }
    
    return FMath::Clamp(1.0f - (float)(ElapsedTime / EstimatedTime), 0.0f, 1.0f);
}

FLinearColor FTimeTrackingManager::CalculateProgressColor(float Percent) const
{
    // Smooth color transition: Green -> Yellow -> Red
    if (Percent > 0.6f) 
    {
        // Green zone (100% to 60%)
        return FLinearColor(0.2f, 0.9f, 0.2f, 1.0f);
    }
    else if (Percent > 0.3f) 
    {
        // Yellow zone (60% to 30%)
        float Factor = (Percent - 0.3f) / 0.3f; // 0 to 1
        FLinearColor Yellow = FLinearColor(1.0f, 0.8f, 0.0f, 1.0f);
        FLinearColor Green = FLinearColor(0.2f, 0.9f, 0.2f, 1.0f);
        return FMath::Lerp(Yellow, Green, Factor);
    }
    else if (Percent > 0.0f)
    {
        // Red zone (30% to 0%)
        float Factor = Percent / 0.3f; // 0 to 1
        FLinearColor Red = FLinearColor(0.9f, 0.2f, 0.2f, 1.0f);
        FLinearColor Yellow = FLinearColor(1.0f, 0.8f, 0.0f, 1.0f);
        return FMath::Lerp(Red, Yellow, Factor);
    }
    else
    {
        // Overtime - pulsing red
        float PulseIntensity = 0.6f + 0.4f * FMath::Sin(FPlatformTime::Seconds() * 5.0f);
        return FLinearColor(0.9f, 0.1f * PulseIntensity, 0.1f * PulseIntensity, 1.0f);
    }
}