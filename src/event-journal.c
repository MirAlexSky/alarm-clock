// SPDX-License-Identifier: GPL-2.0-or-later
#include "event-journal.h"

#include <errno.h>
#include <fcntl.h>
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <string.h>
#include <unistd.h>

#include "config.h"

#define JOURNAL_TYPE G_VARIANT_TYPE("a{sa{sv}}")

typedef struct {
    GVariant *snapshot;
    guint64 revision;
    int failure;
} JournalWrite;

struct _EventJournal {
    gchar *directory;
    gchar *path;
    GHashTable *records;
    GAsyncQueue *results;
    GThreadPool *worker;
    guint64 revision;
    guint64 submitted;
    guint64 committed;
    gboolean waiting;
    gint64 retry_at;
    guint retry_seconds;
    int failure;
};

static int sync_fd(int fd)
{
    int status;
    do {
        status = fsync(fd);
    } while (status < 0 && errno == EINTR);
    return status == 0 ? 0 : errno;
}

static int sync_directory(const gchar *directory)
{
    const int fd = g_open(directory, O_DIRECTORY | O_RDONLY | O_CLOEXEC, 0);
    if (fd < 0)
        return errno;
    const int failure = sync_fd(fd);
    close(fd);
    return failure;
}

static int write_atomic(const EventJournal *journal, GVariant *snapshot)
{
    if (g_mkdir_with_parents(journal->directory, 0700) < 0)
        return errno;
    g_autofree gchar *temporary = g_strconcat(journal->path, ".XXXXXX", NULL);
    const int fd = g_mkstemp_full(temporary, O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0)
        return errno;

    g_autofree gchar *contents = g_variant_print(snapshot, TRUE);
    gsize left = strlen(contents);
    const gchar *cursor = contents;
    int failure = 0;
    while (left) {
        const ssize_t written = write(fd, cursor, left);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            failure = written < 0 ? errno : EIO;
            break;
        }
        cursor += written;
        left -= written;
    }
    if (!failure)
        failure = sync_fd(fd);
    if (close(fd) < 0 && !failure)
        failure = errno;
    if (!failure && g_rename(temporary, journal->path) < 0)
        failure = errno;
    if (failure) {
        g_unlink(temporary);
        return failure;
    }
    failure = sync_directory(journal->directory);
    if (!failure) {
        g_autofree gchar *parent = g_path_get_dirname(journal->directory);
        failure = sync_directory(parent);
    }
    return failure;
}

static void write_done(gpointer data)
{
    JournalWrite *write = data;
    g_variant_unref(write->snapshot);
    g_free(write);
}

static void write_snapshot(gpointer data, gpointer user_data)
{
    JournalWrite *write = data;
    EventJournal *journal = user_data;
    write->failure = write_atomic(journal, write->snapshot);
    g_async_queue_push(journal->results, write);
}

EventJournal *event_journal_new(void)
{
    EventJournal *journal = g_new0(EventJournal, 1);
    journal->directory = g_build_filename(g_get_user_config_dir(), ALARM_PROFILE_DIR, NULL);
    journal->path = g_build_filename(journal->directory, "event-journal", NULL);
    journal->records = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_variant_unref);
    journal->results = g_async_queue_new_full(write_done);
    journal->retry_seconds = 1;

    g_autofree gchar *contents = NULL;
    g_autoptr(GError) error = NULL;
    if (g_file_get_contents(journal->path, &contents, NULL, &error)) {
        g_autoptr(GVariant) snapshot = g_variant_parse(JOURNAL_TYPE, contents, NULL, NULL, NULL);
        if (snapshot) {
            GVariantIter iter;
            gchar *key;
            GVariant *state;
            g_variant_iter_init(&iter, snapshot);
            while (g_variant_iter_next(&iter, "{s@a{sv}}", &key, &state))
                g_hash_table_replace(journal->records, key, state);
        } else {
            g_warning("Event journal could not be read (invalid data)");
        }
    } else if (!g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT)) {
        g_warning("Event journal could not be read (file error %d)", error->code);
    }
    return journal;
}

GVariant *event_journal_lookup(EventJournal *journal, guint kind, guint id)
{
    g_autofree gchar *key = g_strdup_printf("%u:%u", kind, id);
    return g_hash_table_lookup(journal->records, key);
}

void event_journal_record(EventJournal *journal, guint kind, guint id, GVariant *state)
{
    gchar *key = g_strdup_printf("%u:%u", kind, id);
    g_hash_table_replace(journal->records, key, g_variant_ref_sink(state));
    journal->revision++;
}

/* Only immutable snapshots pass to the single writer. */
static gboolean submit(EventJournal *journal)
{
    if (!journal->worker) {
        g_autoptr(GError) error = NULL;
        journal->worker = g_thread_pool_new(write_snapshot, journal, 1, TRUE, &error);
        if (error || !journal->worker) {
            if (journal->worker)
                g_thread_pool_free(journal->worker, TRUE, TRUE);
            journal->worker = NULL;
            return FALSE;
        }
    }

    GVariantBuilder builder;
    g_variant_builder_init(&builder, JOURNAL_TYPE);
    GHashTableIter iter;
    gpointer key, state;
    g_hash_table_iter_init(&iter, journal->records);
    while (g_hash_table_iter_next(&iter, &key, &state))
        g_variant_builder_add(&builder, "{s@a{sv}}", (gchar *)key, g_variant_ref(state));

    JournalWrite *write = g_new0(JournalWrite, 1);
    write->snapshot = g_variant_ref_sink(g_variant_builder_end(&builder));
    write->revision = journal->revision;
    journal->submitted = write->revision;
    journal->waiting = TRUE;
    g_thread_pool_push(journal->worker, write, NULL);
    return TRUE;
}

static const gchar *save_error(int failure)
{
    switch (failure) {
    case ENOSPC:
    case EDQUOT:
        return _("Could not save the alert. Storage is full.");
    case EACCES:
    case EPERM:
    case EROFS:
        return _("Could not save the alert. Storage is read-only or access was denied.");
    case ENOTDIR:
    case EISDIR:
        return _("Could not save the alert. The storage path is blocked.");
    case EAGAIN:
        return _("Could not save the alert. The background writer is unavailable.");
    default:
        return _("Could not save the alert. A storage error occurred.");
    }
}

const gchar *event_journal_error(const EventJournal *journal)
{
    return journal->failure ? save_error(journal->failure) : NULL;
}

static void log_failure(int failure)
{
    g_warning("Event journal write failed: %s (errno %d)", g_strerror(failure), failure);
}

static void retry(EventJournal *journal, gint64 now, int failure)
{
    if (journal->failure != failure)
        log_failure(failure);
    journal->failure = failure;
    journal->retry_at = now + (gint64)journal->retry_seconds * G_USEC_PER_SEC;
    journal->retry_seconds = MIN(30, 2 * journal->retry_seconds);
}

GVariant *event_journal_poll(EventJournal *journal, gint64 now)
{
    GVariant *committed = NULL;
    JournalWrite *write;
    while ((write = g_async_queue_try_pop(journal->results))) {
        journal->waiting = FALSE;
        if (write->failure) {
            retry(journal, now, write->failure);
        } else {
            journal->committed = write->revision;
            journal->retry_at = 0;
            journal->retry_seconds = 1;
            journal->failure = 0;
            g_clear_pointer(&committed, g_variant_unref);
            committed = g_variant_ref(write->snapshot);
        }
        write_done(write);
    }

    if (journal->committed != journal->revision && !journal->waiting && now >= journal->retry_at &&
        !submit(journal))
        retry(journal, now, EAGAIN);
    return committed;
}

void event_journal_free(EventJournal *journal)
{
    if (journal->revision != journal->committed &&
        (!journal->waiting || journal->submitted != journal->revision) &&
        !submit(journal) && journal->failure != EAGAIN)
        log_failure(EAGAIN);
    if (journal->worker)
        g_thread_pool_free(journal->worker, FALSE, TRUE);
    JournalWrite *write;
    while ((write = g_async_queue_try_pop(journal->results))) {
        if (write->revision == journal->revision && write->failure && write->failure != journal->failure)
            log_failure(write->failure);
        write_done(write);
    }
    g_async_queue_unref(journal->results);
    g_hash_table_unref(journal->records);
    g_free(journal->directory);
    g_free(journal->path);
    g_free(journal);
}
