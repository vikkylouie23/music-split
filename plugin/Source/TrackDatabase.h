#pragma once

#include <juce_core/juce_core.h>

struct TrackMetadata
{
    juce::String id;
    juce::String title;
    juce::String filePath;
    juce::String bpm;
    juce::String key;
    juce::Time separationDate;
    juce::String manifestPath;
    juce::String outputDirectory;
    juce::String status;
    juce::String summary;
    juce::String inputMd5;
    juce::String guitarSplitHash;
    int exportCount = 0;
    int stemCount = 0;
    int guitarDetailCount = 0;
    bool success = false;
    juce::var workspace;

    juce::String workspaceKey() const { return id.isNotEmpty() ? id : inputMd5; }
};

class TrackDatabase
{
public:
    TrackDatabase();

    bool refreshFromHistory();
    bool deleteTrackById (const juce::String& trackId);
    static bool saveWorkspace (const juce::File& historyFile, const juce::String& entryKey,
                               const juce::var& snapshot);
    const std::vector<TrackMetadata>& getTracks() const noexcept;

    juce::File getHistorySourceFile() const;
    juce::File getDatabaseFile() const;

private:
    static juce::File getStateDirectory();
    static juce::File getLegacyHistoryFile();
    static TrackMetadata trackFromHistoryEntry (const juce::var& entry);
    static juce::String extractManifestTrackField (const juce::var& manifest, const juce::Identifier& keyName);
    static juce::var trackToVar (const TrackMetadata& track);
    static TrackMetadata trackFromVar (const juce::var& trackVar);

    void loadCacheIfPresent();
    void writeCache() const;

    std::vector<TrackMetadata> tracks;
    juce::Time historyLastModified;
};
