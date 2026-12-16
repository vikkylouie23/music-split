#include "TrackDatabase.h"

#include <algorithm>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace
{
juce::Time timeFromUnixSeconds (const juce::var& value)
{
    return juce::Time ((juce::int64) ((double) value * 1000.0));
}

juce::String fallbackTagValue (const juce::String& value, const juce::String& fallback)
{
    return value.isNotEmpty() ? value : fallback;
}

juce::File getApplicationSupportStateDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile ("Library")
        .getChildFile ("Application Support")
        .getChildFile ("Guitar Stem Split");
}

// Cross-process lock shared with the Python backend's history writer, which
// flocks the same "<history>.json.lock" sibling file.
class ScopedHistoryLock
{
public:
    explicit ScopedHistoryLock (const juce::File& historyFile)
    {
        auto lockPath = historyFile.getParentDirectory()
                            .getChildFile (historyFile.getFileName() + ".lock");
        lockPath.getParentDirectory().createDirectory();
        fd = ::open (lockPath.getFullPathName().toRawUTF8(), O_RDWR | O_CREAT, 0644);
        if (fd < 0)
            return;

        for (int attempt = 0; attempt < 40; ++attempt)
        {
            if (::flock (fd, LOCK_EX | LOCK_NB) == 0)
            {
                locked = true;
                return;
            }
            juce::Thread::sleep (50);
        }

    }

    ~ScopedHistoryLock()
    {
        if (fd >= 0)
        {
            if (locked)
                ::flock (fd, LOCK_UN);
            ::close (fd);
        }
    }

    bool isLocked() const noexcept { return locked; }

private:
    inline static juce::CriticalSection processLock;
    const juce::ScopedLock localLock { processLock };
    int fd = -1;
    bool locked = false;
};

bool writeHistoryAtomically (const juce::File& target, const juce::String& text)
{
    auto temp = target.getParentDirectory()
                    .getChildFile (target.getFileName() + "." + juce::Uuid().toString().substring (0, 8) + ".tmp");
    if (! temp.replaceWithText (text))
        return false;

    if (! temp.replaceFileIn (target))
    {
        temp.deleteFile();
        return false;
    }

    return true;
}
} // namespace

TrackDatabase::TrackDatabase()
{
    loadCacheIfPresent();
    refreshFromHistory();
}

bool TrackDatabase::refreshFromHistory()
{
    const auto historyFile = getHistorySourceFile();

    if (! historyFile.existsAsFile())
    {
        const auto changed = ! tracks.empty();
        tracks.clear();
        historyLastModified = {};
        if (changed)
            writeCache();
        return changed;
    }

    const auto modified = historyFile.getLastModificationTime();
    if (modified == historyLastModified)
        return false;

    const auto parsed = juce::JSON::parse (historyFile.loadFileAsString());
    if (! parsed.isArray())
        return false;

    const auto* array = parsed.getArray();
    if (array == nullptr)
        return false;

    std::vector<TrackMetadata> refreshedTracks;
    refreshedTracks.reserve ((size_t) array->size());

    for (const auto& entry : *array)
    {
        auto track = trackFromHistoryEntry (entry);
        if (track.filePath.isNotEmpty())
            refreshedTracks.push_back (std::move (track));
    }

    std::sort (refreshedTracks.begin(), refreshedTracks.end(),
               [] (const TrackMetadata& a, const TrackMetadata& b)
               {
                   return a.separationDate > b.separationDate;
               });

    tracks = std::move (refreshedTracks);
    historyLastModified = modified;
    writeCache();
    return true;
}

bool TrackDatabase::deleteTrackById (const juce::String& trackId)
{
    if (trackId.isEmpty())
        return false;

    const auto historyFile = getHistorySourceFile();
    if (! historyFile.existsAsFile())
        return false;

    const ScopedHistoryLock historyLock (historyFile);
    if (! historyLock.isLocked())
        return false;

    const auto parsed = juce::JSON::parse (historyFile.loadFileAsString());
    auto* array = parsed.getArray();
    if (array == nullptr)
        return false;

    bool removed = false;
    juce::Array<juce::var> filtered;
    filtered.ensureStorageAllocated (array->size());

    for (const auto& entry : *array)
    {
        auto* object = entry.getDynamicObject();
        if (object != nullptr && object->getProperty ("id").toString() == trackId)
        {
            removed = true;
            continue;
        }

        filtered.add (entry);
    }

    if (! removed)
        return false;

    historyFile.getParentDirectory().createDirectory();
    if (! writeHistoryAtomically (historyFile, juce::JSON::toString (juce::var (filtered), true)))
        return false;

    historyLastModified = {};
    refreshFromHistory();
    return true;
}

bool TrackDatabase::saveWorkspace (const juce::File& historyFile, const juce::String& entryKey,
                                   const juce::var& snapshot)
{
    auto* update = snapshot.getDynamicObject();
    if (entryKey.isEmpty() || update == nullptr || ! historyFile.existsAsFile())
        return false;

    const ScopedHistoryLock historyLock (historyFile);
    if (! historyLock.isLocked())
        return false;

    const auto history = juce::JSON::parse (historyFile.loadFileAsString());
    auto* entries = history.getArray();
    if (entries == nullptr)
        return false;

    // Always modify a fresh copy under the same lock as Python. Other jobs
    // may have been added or removed since the editor last loaded the list.
    for (const auto* field : { "id", "input_md5" })
        for (const auto& entry : *entries)
        {
            auto* object = entry.getDynamicObject();
            if (object == nullptr || object->getProperty (field).toString() != entryKey)
                continue;

            auto workspace = object->getProperty ("workspace");
            if (workspace.getDynamicObject() == nullptr)
                workspace = juce::var (new juce::DynamicObject());
            auto* existing = workspace.getDynamicObject();
            if ((juce::int64) existing->getProperty ("revision") > (juce::int64) update->getProperty ("revision"))
                return true;

            for (const auto& property : update->getProperties())
                existing->setProperty (property.name, property.value);
            object->setProperty ("workspace", workspace);
            object->setProperty ("workspace_updated_at", (double) juce::Time::currentTimeMillis() / 1000.0);
            return writeHistoryAtomically (historyFile, juce::JSON::toString (history, true));
        }
    return false;
}

const std::vector<TrackMetadata>& TrackDatabase::getTracks() const noexcept
{
    return tracks;
}

juce::File TrackDatabase::getHistorySourceFile() const
{
    const auto modern = getStateDirectory().getChildFile ("history.json");
    if (modern.existsAsFile())
        return modern;

    const auto legacy = getLegacyHistoryFile();
    if (legacy.existsAsFile())
        return legacy;

    return modern;
}

juce::File TrackDatabase::getDatabaseFile() const
{
    return getStateDirectory().getChildFile ("tracks.json");
}

juce::File TrackDatabase::getStateDirectory()
{
    return getApplicationSupportStateDirectory();
}

juce::File TrackDatabase::getLegacyHistoryFile()
{
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
        .getChildFile (".guitar_stem_split")
        .getChildFile ("history.json");
}

TrackMetadata TrackDatabase::trackFromHistoryEntry (const juce::var& entry)
{
    TrackMetadata track;
    auto* object = entry.getDynamicObject();
    if (object == nullptr)
        return track;

    track.id = object->getProperty ("id").toString();
    track.filePath = object->getProperty ("input_file").toString();
    track.title = juce::File (track.filePath).getFileNameWithoutExtension();
    track.manifestPath = object->getProperty ("manifest_file").toString();
    track.outputDirectory = object->getProperty ("output_dir").toString();
    track.summary = object->getProperty ("summary").toString();
    track.inputMd5 = object->getProperty ("input_md5").toString();
    track.guitarSplitHash = object->getProperty ("guitar_split_hash").toString();
    track.exportCount = (int) object->getProperty ("export_count");
    track.stemCount = (int) object->getProperty ("stem_count");
    track.guitarDetailCount = (int) object->getProperty ("guitar_detail_count");
    track.success = (bool) object->getProperty ("success");
    track.workspace = object->getProperty ("workspace");
    track.status = track.success ? "Ready" : "Failed";
    track.separationDate = timeFromUnixSeconds (object->getProperty ("created_at"));

    const auto manifest = object->getProperty ("manifest");
    track.bpm = fallbackTagValue (extractManifestTrackField (manifest, "bpm"), "--");
    track.key = fallbackTagValue (extractManifestTrackField (manifest, "key"), "--");

    return track;
}

juce::String TrackDatabase::extractManifestTrackField (const juce::var& manifest, const juce::Identifier& keyName)
{
    auto* manifestObject = manifest.getDynamicObject();
    if (manifestObject == nullptr)
        return {};

    if (manifestObject->hasProperty (keyName))
        return manifestObject->getProperty (keyName).toString();

    auto trackMetadata = manifestObject->getProperty ("track_metadata");
    auto* trackObject = trackMetadata.getDynamicObject();
    if (trackObject != nullptr && trackObject->hasProperty (keyName))
        return trackObject->getProperty (keyName).toString();

    return {};
}

juce::var TrackDatabase::trackToVar (const TrackMetadata& track)
{
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("id", track.id);
    object->setProperty ("title", track.title);
    object->setProperty ("filePath", track.filePath);
    object->setProperty ("bpm", track.bpm);
    object->setProperty ("key", track.key);
    object->setProperty ("separationDate", track.separationDate.toMilliseconds());
    object->setProperty ("manifestPath", track.manifestPath);
    object->setProperty ("outputDirectory", track.outputDirectory);
    object->setProperty ("status", track.status);
    object->setProperty ("summary", track.summary);
    object->setProperty ("inputMd5", track.inputMd5);
    object->setProperty ("guitarSplitHash", track.guitarSplitHash);
    object->setProperty ("exportCount", track.exportCount);
    object->setProperty ("stemCount", track.stemCount);
    object->setProperty ("guitarDetailCount", track.guitarDetailCount);
    object->setProperty ("success", track.success);
    object->setProperty ("workspace", track.workspace);
    return juce::var (object.release());
}

TrackMetadata TrackDatabase::trackFromVar (const juce::var& trackVar)
{
    TrackMetadata track;
    auto* object = trackVar.getDynamicObject();
    if (object == nullptr)
        return track;

    track.id = object->getProperty ("id").toString();
    track.title = object->getProperty ("title").toString();
    track.filePath = object->getProperty ("filePath").toString();
    track.bpm = object->getProperty ("bpm").toString();
    track.key = object->getProperty ("key").toString();
    track.separationDate = juce::Time ((juce::int64) object->getProperty ("separationDate"));
    track.manifestPath = object->getProperty ("manifestPath").toString();
    track.outputDirectory = object->getProperty ("outputDirectory").toString();
    track.status = object->getProperty ("status").toString();
    track.summary = object->getProperty ("summary").toString();
    track.inputMd5 = object->getProperty ("inputMd5").toString();
    track.guitarSplitHash = object->getProperty ("guitarSplitHash").toString();
    track.exportCount = (int) object->getProperty ("exportCount");
    track.stemCount = (int) object->getProperty ("stemCount");
    track.guitarDetailCount = (int) object->getProperty ("guitarDetailCount");
    track.success = (bool) object->getProperty ("success");
    track.workspace = object->getProperty ("workspace");
    return track;
}

void TrackDatabase::loadCacheIfPresent()
{
    const auto file = getDatabaseFile();
    if (! file.existsAsFile())
        return;

    const auto parsed = juce::JSON::parse (file.loadFileAsString());
    auto* array = parsed.getArray();
    if (array == nullptr)
        return;

    tracks.clear();
    tracks.reserve ((size_t) array->size());

    for (const auto& entry : *array)
    {
        auto track = trackFromVar (entry);
        if (track.filePath.isNotEmpty())
            tracks.push_back (std::move (track));
    }
}

void TrackDatabase::writeCache() const
{
    auto file = getDatabaseFile();
    file.getParentDirectory().createDirectory();

    juce::Array<juce::var> serialized;
    for (const auto& track : tracks)
        serialized.add (trackToVar (track));

    file.replaceWithText (juce::JSON::toString (juce::var (serialized), true));
}
