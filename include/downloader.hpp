#pragma once
#include "enchor.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fret {
// Searches Chorus Encore and downloads charts into the song library on a
// worker thread, so the screen keeps drawing while the network is slow. The
// UI posts jobs and reads a snapshot each frame.
class Downloader {
  public:
    enum class State { Idle, Searching, Downloading };
    struct View {
        State state = State::Idle;
        std::vector<enchor::Chart> results;
        std::string query, error, status;
        int found = 0, page = 0;
        float progress = 0;     // of the current download, 0..1
        double megabytes = 0;   // downloaded so far
        int downloads = 0;      // finished this session
        std::string lastFolder; // the newest finished download
        // The chart downloading now (md5 and title), and those waiting, in order.
        std::string current, currentName;
        std::vector<std::string> queued;
        // A chart fetched to listen to before downloading it (see preview()).
        enum class Preview { None, Fetching, Ready, Failed } preview = Preview::None;
        std::string previewMd5, previewError;
        std::filesystem::path previewFolder; // the unpacked chart, once Ready
        float previewProgress = 0;
        bool more() const { return int(results.size()) < found; }
    };

    explicit Downloader(std::filesystem::path library);
    ~Downloader();
    Downloader(const Downloader &) = delete;
    Downloader &operator=(const Downloader &) = delete;

    // A new query replaces the results; nextPage() appends to them. A search
    // runs before the next queued download.
    void search(const std::string &query);
    void nextPage();
    // Adds a chart to the download queue; one already queued or downloading is ignored.
    void download(const enchor::Chart &chart);
    // Takes a chart off the queue if it has not started.
    void unqueue(const std::string &md5);
    // Fetches a chart into a hidden folder in the library so it can be heard
    // before it is downloaded, on its own thread so it never waits behind the
    // queue. A newer request replaces an older one. Downloading the previewed
    // chart afterwards moves that folder into place instead of fetching it again.
    void preview(const enchor::Chart &chart);
    void stopPreview();
    // Abandons the download in progress.
    void cancel();
    // Abandons the download in progress and empties the queue.
    void cancelAll();
    View view() const;
    // Downloads finished so far: cheap enough to poll every frame.
    int completed() const;
    bool busy() const; // downloading, or charts waiting
    bool inLibrary(const enchor::Chart &chart) const;

    // Cover art, fetched on its own thread so it never waits behind a
    // download. Only the latest request is fetched; older ones still waiting
    // are dropped, so scrolling fast does not queue up every cover passed.
    void wantArt(const std::string &url);
    // The image file for `url`: null until it arrives, empty if it failed.
    std::shared_ptr<const std::string> art(const std::string &url) const;
    // Sockets and curl, started by whichever thread needs them first. Public
    // for FTP mode: the console's socket service can only be started once, so
    // the server shares this one. Throws if networking cannot start.
    void startNetwork();

  private:
    struct Network;
    void runArt();
    struct Job {
        enum class Kind { None, Search, Download } kind = Kind::None;
        std::string query;
        int page = 1;
        enchor::Chart chart;
    };
    void run();
    void runSearch(const Job &job);
    void runDownload(const Job &job);
    void runPreview();
    // Downloads a chart's .sng to `temp`; `progress` gets 0..1 and returns
    // false to abort.
    void fetchSng(const enchor::Chart &chart, const std::filesystem::path &temp,
                  const std::function<bool(double, double)> &progress);
    // Deletes leftover preview folders except `keep`; ones still open stay.
    void clearPreviews(const std::filesystem::path &keep = {});

    std::filesystem::path library;
    mutable std::mutex mutex;
    std::condition_variable wake;
    Job pending;           // searches only
    std::deque<enchor::Chart> queue; // downloads waiting their turn
    View state;
    std::atomic<bool> stopping{false}, cancelled{false};
    std::mutex networkMutex;
    std::unique_ptr<Network> network;
    // Covers by URL, newest last; a few dozen at most.
    std::string artWanted;
    std::vector<std::pair<std::string, std::shared_ptr<const std::string>>> artCache;
    std::condition_variable artWake;
    // The chart wanted for previewing, and whether the worker has picked it up.
    enchor::Chart previewWanted;
    bool previewPending = false;
    std::atomic<bool> previewStop{false};
    std::condition_variable previewWake;
    std::thread worker, artWorker, previewWorker;
};
} // namespace fret
