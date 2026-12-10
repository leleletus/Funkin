/*
 * Self-update of the Switch port (nx.installer.NXUpdater): asks GitHub's API for the latest release of the port,
 * downloads its Funkin.nro next to the running one, checks size and SHA-256 and swaps the files; the player then
 * closes the game and opens it again.
 * Plain C on top of nx_install_download.h (libcurl, SHA-256, progress), like the asset installer.
 *
 * The new file is written to "<nro>.new"; only a verified file replaces the running one, which is kept as
 * "<nro>.old" until the next launch (NXUpdater deletes it), so a failed or interrupted update never leaves the game
 * without a working .nro.
 */
#ifndef NX_UPDATE_H
#define NX_UPDATE_H

#include "nx_install_download.h"

#define NXU_TRIES 5

typedef struct
{
  char *data;
  size_t cap;
  size_t len;
} nxu_buffer;

static size_t nxu_buffer_write(char *data, size_t size, size_t count, void *user)
{
  nxu_buffer *b = (nxu_buffer *)user;
  size_t n = size * count;
  if (b->len + n + 1 > b->cap) return 0; /* larger than expected: not the answer we asked for */
  memcpy(b->data + b->len, data, n);
  b->len += n;
  b->data[b->len] = 0;
  return n;
}

static void nxu_common(CURL *curl, const char *user_agent)
{
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); /* release assets redirect to GitHub's storage */
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, user_agent);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
}

/*
 * GET into memory (the API answer, a .sha256 file). Returns the length read, or -1. *status gets the HTTP status.
 * Gives up after `timeout_seconds` in total: the boot does not wait longer than that for an update check.
 */
static long nxu_get(const char *url, const char *user_agent, long timeout_seconds, char *out, size_t cap, long *status)
{
  nxu_buffer buffer;
  struct curl_slist *headers = NULL;
  CURLcode rc;
  CURL *curl = curl_easy_init();
  *status = 0;
  if (!curl) return -1;
  buffer.data = out;
  buffer.cap = cap;
  buffer.len = 0;
  out[0] = 0;
  headers = curl_slist_append(headers, "Accept: application/vnd.github+json");
  nxu_common(curl, user_agent);
  curl_easy_setopt(curl, CURLOPT_URL, url);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, nxu_buffer_write);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
  rc = curl_easy_perform(curl);
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, status);
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  return rc == CURLE_OK ? (long)buffer.len : -1;
}

/*
 * Downloads `url` to `dest` ("<nro>.new"), expecting `size` bytes whose SHA-256 is `sha_hex` (lowercase hex).
 * Blocking, with retries: call it from a worker thread and read `p` from the UI. On return p->state is NXD_DONE (the
 * file is in place and verified), NXD_FAILED (see p->error) or NXD_CANCELLED.
 */
static void nxu_download(const char *url, const char *dest, uint64_t size, const char *sha_hex, const char *user_agent,
                         nxd_progress *p)
{
  int tries;
  time_t started = time(NULL);
  p->state = NXD_RUNNING;
  p->files_total = 1;
  p->files_done = 0;
  p->bytes_total = size;
  p->error[0] = 0;
  for (tries = 0; tries < NXU_TRIES && !p->cancel; tries++)
  {
    nxd_sink sink;
    uint8_t digest[32];
    char hex[65];
    CURLcode rc;
    long status = 0;
    CURL *curl = curl_easy_init();
    if (!curl)
    {
      snprintf(p->error, sizeof(p->error), "curl_easy_init failed");
      break;
    }
    memset(&sink, 0, sizeof(sink));
    sink.file = fopen(dest, "wb");
    if (!sink.file)
    {
      snprintf(p->error, sizeof(p->error), "Can't write %.200s (errno %d)", dest, errno);
      curl_easy_cleanup(curl);
      break;
    }
    sink.expected = size;
    sink.progress = p;
    p->bytes_done = 0;
    nxi_sha256_init(&sink.hash);
    nxu_common(curl, user_agent);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, nxd_abort_check);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, p);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, nxd_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    fclose(sink.file);
    {
      double elapsed = difftime(time(NULL), started);
      if (elapsed > 0) p->bytes_per_second = (double)p->bytes_done / elapsed;
    }
    if (rc == CURLE_OK && status == 200 && sink.written == size)
    {
      nxi_sha256_final(&sink.hash, digest);
      nxi_hex(digest, 32, hex);
      if (strcmp(hex, sha_hex) == 0)
      {
        p->files_done = 1;
        p->state = NXD_DONE;
        return;
      }
      snprintf(p->error, sizeof(p->error), "The downloaded file doesn't match the release's SHA-256");
      remove(dest);
      p->state = NXD_FAILED;
      return; /* the same bytes would come again: no retry */
    }
    remove(dest);
    p->http_status = status;
    if (p->cancel) break;
    if (rc == CURLE_OK && status == 404)
    {
      snprintf(p->error, sizeof(p->error), "The release file is not on GitHub any more (404)");
      p->state = NXD_FAILED;
      return;
    }
    snprintf(p->error, sizeof(p->error), "%.200s", rc == CURLE_OK ? "GitHub answered with an error" : curl_easy_strerror(rc));
    nxd_sleep(p, 5 * (tries + 1));
  }
  remove(dest);
  p->state = p->cancel ? NXD_CANCELLED : NXD_FAILED;
}

/*
 * Puts the verified "<nro>.new" in place of the running .nro, keeping the old one as "<nro>.old". The RomFS of the
 * running .nro is unmounted first (the game is about to exit) and mounted again if the files could not be swapped.
 * Returns 0, or -1 if nothing changed.
 */
static int nxu_install(const char *nro, const char *fresh)
{
  char old[NXI_MAX_PATH + 8];
  snprintf(old, sizeof(old), "%s.old", nro);
#ifdef __SWITCH__
  romfsExit();
#endif
  remove(old);
  if (rename(nro, old) != 0) goto failed;
  if (rename(fresh, nro) != 0)
  {
    rename(old, nro);
    goto failed;
  }
  return 0;
failed:
  /* The running .nro is back in place: mount its RomFS again, the game may go on without updating. */
#ifdef __SWITCH__
  romfsInit();
#endif
  return -1;
}

#endif
