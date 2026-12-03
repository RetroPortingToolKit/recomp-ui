#ifndef LAUNCHER_MOD_PREPARATION_H
#define LAUNCHER_MOD_PREPARATION_H

#include "launcher_mod_commit_job.h"
#include "../recomp_launcher.h"
#include <cstdio>

/* Backend-owned policy around the actual joined worker. The provider owns
 * readiness; the observed key only coalesces requests and prevents a failed
 * preparation from retrying every frame. It never authorizes a launch. */
class LauncherModPreparation {
public:
    enum class Request { None, Ready, Queued, Failed };
    enum class Completion { None, Prepared, Launch, Failed, Closed };
    LauncherModCommitJob job;

    static bool supports(const RecompLauncherCModProvider* provider, bool in_session) {
        return !in_session && provider &&
               (provider->prepare_with_progress || provider->commit_worker_safe) &&
               provider->commit && provider->try_commit && provider->preparation_revision;
    }

    Request prepare_if_changed(const RecompLauncherCModProvider* provider,
                               bool in_session, const char* image) {
        if (job.pending() || !supports(provider, in_session) || !image || !image[0])
            return Request::None;
        if (callback_failed_ && observed_ && provider == provider_ && image_ == image)
            return Request::None;
        unsigned long long revision = 0;
        if (!read_revision(provider, revision)) {
            observe(provider, image, 0);
            callback_failed_ = true;
            return Request::Failed;
        }
        if (observed_ && provider == provider_ && image_ == image && revision_ == revision)
            return Request::None;
        if (!observe(provider, image, revision)) return Request::Failed;
        return request(provider, image, false);
    }

    Request launch(const RecompLauncherCModProvider* provider,
                   bool in_session, const char* image) {
        if (job.pending()) return Request::Queued;
        error_[0] = '\0';
        callback_failed_ = false; // Explicit PLAY may retry a failed callback.
        if (!provider || !provider->commit) return Request::Ready;
        /* Preparation-only providers keep settings and other UI-owned commit
         * side effects on this thread, even if legacy worker opt-in is set.
         * PLAY can use the cheap ticket without a warm revision callback. */
        if (!in_session && provider->prepare_with_progress) {
            if (provider->try_commit) {
                if (provider->preparation_revision) {
                    unsigned long long revision = 0;
                    if (!read_revision(provider, revision)) return Request::Failed;
                    if (!observe(provider, image ? image : "", revision)) return Request::Failed;
                }
                return request(provider, image ? image : "", true);
            }
            return queue(provider, image, true);
        }
        if (supports(provider, in_session)) {
            unsigned long long revision = 0;
            if (!read_revision(provider, revision)) return Request::Failed;
            if (!observe(provider, image ? image : "", revision)) return Request::Failed;
            return request(provider, image ? image : "", true);
        }
        /* A commit-only provider is never prepared automatically. Existing
         * worker opt-in applies to PLAY; in-session callers remain synchronous. */
        if (!in_session && provider->commit_worker_safe)
            return queue(provider, image, true);
        if (provider->commit(provider->ctx, image ? image : "")) return Request::Ready;
        copy_error(provider->last_error ? provider->last_error(provider->ctx) : nullptr);
        return Request::Failed;
    }

    bool launches_on_success() const { return launch_; }
    Completion finish(bool close_requested) {
        if (!job.finish()) return Completion::None;
        if (close_requested) return Completion::Closed;
        if (job.cancelled()) {
            copy_error("Preparation canceled.");
            return Completion::Failed;
        }
        if (!job.result()) return Completion::Failed;
        /* finish() has joined the worker. Recheck the captured media ticket
         * before touching settings: a source may have changed during handoff.
         * UI/controller persistence cannot overlap the subsequent commit. */
        if (launch_ && preparation_only_) {
            if (final_try_commit_ &&
                !media_ready_on_ui(final_try_commit_, final_error_, final_ctx_, final_image_.c_str()))
                return Completion::Failed;
            if (!commit_on_ui(final_commit_, final_error_, final_ctx_, final_image_.c_str()))
                return Completion::Failed;
        }
        return launch_ ? Completion::Launch : Completion::Prepared;
    }
    const char* error() const { return error_[0] ? error_.data() : job.error(); }

private:
    bool read_revision(const RecompLauncherCModProvider* provider,
                       unsigned long long& revision) {
        try {
            revision = provider->preparation_revision(provider->ctx);
            return true;
        } catch (const std::exception& e) { copy_error(e.what()); }
          catch (...) { copy_error("The mod preparation callback raised an exception."); }
        callback_failed_ = true;
        return false;
    }
    bool observe(const RecompLauncherCModProvider* provider, const char* image,
                 unsigned long long revision) {
        try { image_ = image; }
        catch (const std::exception& e) { copy_error(e.what()); return false; }
        provider_ = provider;
        revision_ = revision;
        observed_ = true;
        callback_failed_ = false;
        return true;
    }
    Request request(const RecompLauncherCModProvider* provider, const char* image,
                    bool launch) {
        error_[0] = '\0';
        try {
            const int ready = provider->try_commit(provider->ctx, image);
            if (ready == 1) {
                if (launch && provider->prepare_with_progress)
                    return commit_on_ui(provider->commit, provider->last_error,
                                        provider->ctx, image)
                        ? Request::Ready : Request::Failed;
                return Request::Ready;
            }
            if (ready != 0) {
                copy_error(provider->last_error ? provider->last_error(provider->ctx) : nullptr);
                return Request::Failed;
            }
        } catch (const std::exception& e) {
            copy_error(e.what()); callback_failed_ = true;
            return Request::Failed;
        } catch (...) {
            copy_error("The mod preparation callback raised an exception."); callback_failed_ = true;
            return Request::Failed;
        }
        return queue(provider, image, launch);
    }
    Request queue(const RecompLauncherCModProvider* provider, const char* image,
                  bool launch) {
        preparation_only_ = provider->prepare_with_progress != nullptr;
        if (preparation_only_) {
            try { final_image_ = image ? image : ""; }
            catch (const std::exception& e) {
                copy_error(e.what()); return Request::Failed;
            }
            final_commit_ = provider->commit;
            final_try_commit_ = provider->try_commit;
            final_error_ = provider->last_error;
            final_ctx_ = provider->ctx;
        }
        launch_ = launch;
        return job.queue(provider->commit, provider->last_error, provider->ctx, image,
                         preparation_only_ ? provider->prepare_with_progress
                                           : provider->commit_with_progress)
            ? Request::Queued : Request::Failed;
    }
    bool commit_on_ui(LauncherModCommitJob::Commit commit,
                      LauncherModCommitJob::LastError last_error,
                      void* ctx, const char* image) {
        try {
            if (commit(ctx, image ? image : "")) return true;
            copy_error(last_error ? last_error(ctx) : nullptr);
        } catch (const std::exception& e) { copy_error(e.what()); }
          catch (...) { copy_error("The mod commit callback raised an exception."); }
        return false;
    }
    bool media_ready_on_ui(int (*try_commit)(void*, const char*),
                           LauncherModCommitJob::LastError last_error,
                           void* ctx, const char* image) {
        try {
            const int ready = try_commit(ctx, image);
            if (ready == 1) return true;
            if (ready == 0)
                copy_error("Selected media changed. Choose Play to prepare it again.");
            else copy_error(last_error ? last_error(ctx) : nullptr);
        } catch (const std::exception& e) { copy_error(e.what()); }
          catch (...) { copy_error("The mod preparation callback raised an exception."); }
        return false;
    }
    void copy_error(const char* text) {
        std::snprintf(error_.data(), error_.size(), "%s",
                      text && text[0] ? text : "The mod operation failed.");
    }
    const RecompLauncherCModProvider* provider_ = nullptr;
    std::string image_;
    unsigned long long revision_ = 0;
    bool observed_ = false, launch_ = false, callback_failed_ = false;
    bool preparation_only_ = false;
    LauncherModCommitJob::Commit final_commit_ = nullptr;
    int (*final_try_commit_)(void*, const char*) = nullptr;
    LauncherModCommitJob::LastError final_error_ = nullptr;
    void* final_ctx_ = nullptr;
    std::string final_image_;
    std::array<char, 1024> error_{};
};

#endif
