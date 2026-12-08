/* SPDX-License-Identifier: GPL-3.0-only */
/* Native on-device System Update client for Retronos TG5050:
 *   zyperos-update <check|download|rollback|confirm|status>
 *                  [--card DIR] [--device NAME] [--channel STABLE|TEST] [--source URL]
 *
 * Implements zyperos.elf's status/lock/latest-system.txt contract (src/main.c,
 * src/sysupdate.c, src/update_screen.c) and stages verified rootfs SquashFS
 * images to <card>/.dev/root-update.squashfs for p4 /init atomic flashing. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ctype.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <openssl/evp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

/* Use LAN filesrv during private repo development; switch back to GitHub Releases once public:
 *   https://github.com/tradaonline/retronos/releases/latest/download/retronos-tg5050-update.txt */
#define DEFAULT_STABLE_URL \
	"http://192.168.1.13:8118/files/retronos-tg5050-update.txt"
#define DEFAULT_TEST_URL \
	"http://192.168.1.13:8118/files/retronos-tg5050-test-update.txt"

#define MANIFEST_NAME_STABLE "retronos-tg5050-update.txt"
#define MANIFEST_NAME_TEST   "retronos-tg5050-test-update.txt"
#define MIN_BATTERY_PCT      25
#define SPACE_MARGIN_BYTES   (32ULL * 1024ULL * 1024ULL)
#define UP_PATH_BUF          1024
#define UP_DIR_BUF           512

typedef struct {
	char version[32];
	unsigned long long size;
	char sha256[65];
	char url[1024];
	char notes[16][256];
	int nnotes;
} manifest_t;

typedef struct {
	char *data;
	size_t len;
	size_t cap;
} mem_buf;

static struct {
	char card[UP_DIR_BUF];
	char device[64];
	char channel[16];
	char state_dir[UP_PATH_BUF - 128];
	char root_dir[UP_PATH_BUF - 128];
	char installed[32];
	char source_override[768];
} g_cfg;

static void copy_trunc(char *dst, size_t n, const char *src)
{
	if (!n) return;
	snprintf(dst, n, "%.*s", (int)(n - 1), src ? src : "");
}

static int mkdir_p(const char *path, mode_t mode)
{
	char tmp[UP_PATH_BUF];
	size_t len;

	copy_trunc(tmp, sizeof tmp, path);
	len = strlen(tmp);
	if (len == 0) return 0;
	if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
	for (char *p = tmp + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
			*p = '/';
		}
	}
	if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
	return 0;
}

static bool read_first_line(const char *path, char *buf, size_t n)
{
	FILE *f = fopen(path, "r");

	if (!f) { buf[0] = '\0'; return false; }
	if (!fgets(buf, (int)n, f)) buf[0] = '\0';
	fclose(f);
	buf[strcspn(buf, "\r\n")] = '\0';
	return buf[0] != '\0';
}

static int su_version_cmp(const char *a, const char *b)
{
	for (int i = 0; i < 3; i++) {
		char *ea, *eb;
		unsigned long x = strtoul(a, &ea, 10), y = strtoul(b, &eb, 10);
		if (x != y) return x < y ? -1 : 1;
		a = ea;
		b = eb;
		if (*a == '.') a++;
		if (*b == '.') b++;
	}
	if (*a == '-' && *b != '-') return -1;
	if (*b == '-' && *a != '-') return 1;
	if (*a != '-') return strcmp(a, b) < 0 ? -1 : strcmp(a, b) > 0;
	a++;
	b++;
	while (*a && *b) {
		size_t na = strcspn(a, "."), nb = strcspn(b, ".");
		int da = na && strspn(a, "0123456789") >= na;
		int db = nb && strspn(b, "0123456789") >= nb;

		if (da && db) {
			unsigned long x = strtoul(a, NULL, 10), y = strtoul(b, NULL, 10);
			if (x != y) return x < y ? -1 : 1;
		} else if (da != db) {
			return da ? -1 : 1;
		} else {
			int c = memcmp(a, b, na < nb ? na : nb);
			if (c) return c < 0 ? -1 : 1;
			if (na != nb) return na < nb ? -1 : 1;
		}
		a += na;
		b += nb;
		if (*a == '.') a++;
		if (*b == '.') b++;
	}
	return *a ? 1 : *b ? -1 : 0;
}

static void write_status(const char *state, const char *version,
                         unsigned long long download, unsigned long long done,
                         unsigned long long total, unsigned long long need,
                         const char *msg)
{
	char path[UP_PATH_BUF], tmp[UP_PATH_BUF];
	FILE *f;

	snprintf(path, sizeof path, "%s/status", g_cfg.state_dir);
	snprintf(tmp, sizeof tmp, "%s/status.tmp", g_cfg.state_dir);
	f = fopen(tmp, "w");
	if (!f) return;
	fprintf(f, "state %s\n", state);
	fprintf(f, "installed %s\n", g_cfg.installed);
	if (version && version[0]) fprintf(f, "version %s\n", version);
	fprintf(f, "kind system\n");
	if (download > 0) fprintf(f, "download %llu\n", download);
	if (done > 0)     fprintf(f, "done %llu\n", done);
	if (total > 0)    fprintf(f, "total %llu\n", total);
	if (need > 0)     fprintf(f, "need %llu\n", need);
	if (msg && msg[0]) fprintf(f, "message %s\n", msg);
	fprintf(f, "time %lld\n", (long long)time(NULL));
	fflush(f);
	fsync(fileno(f));
	fclose(f);
	rename(tmp, path);
}

static size_t mem_write_cb(void *ptr, size_t size, size_t nmemb, void *userdata)
{
	mem_buf *b = userdata;
	size_t n = size * nmemb;

	if (b->len + n + 1 > 4u * 1024u * 1024u) return 0;
	if (b->len + n + 1 > b->cap) {
		size_t ncap = b->cap ? b->cap * 2 : 8192;
		while (ncap < b->len + n + 1) ncap *= 2;
		char *p = realloc(b->data, ncap);
		if (!p) return 0;
		b->data = p;
		b->cap = ncap;
	}
	memcpy(b->data + b->len, ptr, n);
	b->len += n;
	b->data[b->len] = '\0';
	return n;
}

static void configure_curl_tls(CURL *curl)
{
	char cacert[UP_PATH_BUF];

	snprintf(cacert, sizeof cacert, "%s/cacert.pem", g_cfg.root_dir);
	if (access(cacert, R_OK) == 0)
		curl_easy_setopt(curl, CURLOPT_CAINFO, cacert);
}

static void resolve_manifest_url(char *out, size_t n)
{
	char src[768] = "";
	const char *mname = strcmp(g_cfg.channel, "test") == 0
	                  ? MANIFEST_NAME_TEST : MANIFEST_NAME_STABLE;

	if (g_cfg.source_override[0]) {
		copy_trunc(src, sizeof src, g_cfg.source_override);
	} else {
		char p[UP_PATH_BUF];
		snprintf(p, sizeof p, "%s/source", g_cfg.state_dir);
		read_first_line(p, src, sizeof src);
	}
	if (!src[0]) {
		copy_trunc(out, n,
		           strcmp(g_cfg.channel, "test") == 0 ? DEFAULT_TEST_URL : DEFAULT_STABLE_URL);
		return;
	}
	size_t l = strlen(src);
	if (l > 0 && src[l - 1] == '/')
		snprintf(out, n, "%s%s", src, mname);
	else if (l > 4 && strcmp(src + l - 4, ".txt") != 0)
		snprintf(out, n, "%s/%s", src, mname);
	else
		copy_trunc(out, n, src);
}

static void resolve_asset_url(const char *manifest_url, const char *raw, char *out, size_t n)
{
	if (strncmp(raw, "http://", 7) == 0 || strncmp(raw, "https://", 8) == 0 ||
	    strncmp(raw, "file://", 7) == 0) {
		copy_trunc(out, n, raw);
		return;
	}
	const char *slash = strrchr(manifest_url, '/');
	if (slash && n > 2) {
		int dirlen = (int)(slash - manifest_url);
		if (dirlen > (int)(n - 2)) dirlen = (int)(n - 2);
		if (dirlen < 0) dirlen = 0;
		snprintf(out, n, "%.*s/%.*s", dirlen, manifest_url,
		         (int)(n - (size_t)dirlen - 2), raw);
	} else {
		copy_trunc(out, n, raw);
	}
}

static bool valid_sha_hex(const char *s)
{
	if (strlen(s) != 64) return false;
	for (int i = 0; i < 64; i++)
		if (!isxdigit((unsigned char)s[i])) return false;
	return true;
}

static bool parse_manifest(const char *text, const char *manifest_url, manifest_t *m)
{
	char hdr[64] = "";
	const char *p = text;
	bool saw_hdr = false;

	memset(m, 0, sizeof *m);
	while (p && *p) {
		const char *e = strchr(p, '\n');
		size_t n = e ? (size_t)(e - p) : strlen(p);
		char line[1280];

		if (n >= sizeof line) n = sizeof line - 1;
		memcpy(line, p, n);
		line[n] = '\0';
		if (n > 0 && line[n - 1] == '\r') line[n - 1] = '\0';
		p = e ? e + 1 : NULL;

		if (!line[0] || line[0] == '#') continue;
		if (!saw_hdr) {
			copy_trunc(hdr, sizeof hdr, line);
			if (strcmp(hdr, "retronos-update 1") != 0) return false;
			saw_hdr = true;
			continue;
		}
		if (strncmp(line, "version ", 8) == 0) {
			copy_trunc(m->version, sizeof m->version, line + 8);
		} else if (strncmp(line, "size ", 5) == 0) {
			m->size = strtoull(line + 5, NULL, 10);
		} else if (strncmp(line, "sha256 ", 7) == 0) {
			copy_trunc(m->sha256, sizeof m->sha256, line + 7);
			for (int i = 0; m->sha256[i]; i++)
				m->sha256[i] = (char)tolower((unsigned char)m->sha256[i]);
		} else if (strncmp(line, "url ", 4) == 0) {
			resolve_asset_url(manifest_url, line + 4, m->url, sizeof m->url);
		} else if (strncmp(line, "note ", 5) == 0 && m->nnotes < 16) {
			copy_trunc(m->notes[m->nnotes++], sizeof m->notes[0], line + 5);
		}
	}
	return saw_hdr && m->version[0] && m->size > 0 && valid_sha_hex(m->sha256) && m->url[0];
}

static bool write_latest_system(const manifest_t *m)
{
	char path[UP_PATH_BUF], tmp[UP_PATH_BUF];
	FILE *f;

	snprintf(path, sizeof path, "%s/latest-system.txt", g_cfg.state_dir);
	snprintf(tmp, sizeof tmp, "%s/latest-system.txt.tmp", g_cfg.state_dir);
	f = fopen(tmp, "w");
	if (!f) return false;
	fprintf(f, "#version %s\n#size %llu\n#sha256 %s\n#url %s\n",
	        m->version, m->size, m->sha256, m->url);
	for (int i = 0; i < m->nnotes; i++)
		fprintf(f, "note %s\n", m->notes[i]);
	fflush(f);
	fsync(fileno(f));
	fclose(f);
	return rename(tmp, path) == 0;
}

static bool load_cached_manifest(manifest_t *m)
{
	char path[UP_PATH_BUF], line[1280];
	FILE *f;

	memset(m, 0, sizeof *m);
	snprintf(path, sizeof path, "%s/latest-system.txt", g_cfg.state_dir);
	f = fopen(path, "r");
	if (!f) return false;
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (strncmp(line, "#version ", 9) == 0)
			copy_trunc(m->version, sizeof m->version, line + 9);
		else if (strncmp(line, "#size ", 6) == 0)
			m->size = strtoull(line + 6, NULL, 10);
		else if (strncmp(line, "#sha256 ", 8) == 0)
			copy_trunc(m->sha256, sizeof m->sha256, line + 8);
		else if (strncmp(line, "#url ", 5) == 0)
			copy_trunc(m->url, sizeof m->url, line + 5);
		else if (strncmp(line, "note ", 5) == 0 && m->nnotes < 16)
			copy_trunc(m->notes[m->nnotes++], sizeof m->notes[0], line + 5);
	}
	fclose(f);
	return m->version[0] && m->size > 0 && valid_sha_hex(m->sha256) && m->url[0];
}

static bool fetch_manifest(manifest_t *m, char *err, size_t errn)
{
	char url[1280];
	CURL *curl;
	CURLcode rc;
	long code = 0;
	mem_buf buf = {0};

	resolve_manifest_url(url, sizeof url);
	curl = curl_easy_init();
	if (!curl) {
		snprintf(err, errn, "curl init failed");
		return false;
	}
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "Retronos-TG5050-OTA/1.0");
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, mem_write_cb);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buf);
	char eb[CURL_ERROR_SIZE] = "";
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, eb);
	configure_curl_tls(curl);

	rc = curl_easy_perform(curl);
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
	curl_easy_cleanup(curl);

	if (rc != CURLE_OK || (strncmp(url, "http", 4) == 0 && code != 200)) {
		snprintf(err, errn, "fetch failed (%s, rc=%d, http %ld)",
		         eb[0] ? eb : curl_easy_strerror(rc), (int)rc, code);
		free(buf.data);
		return false;
	}
	if (!buf.data || !parse_manifest(buf.data, url, m)) {
		snprintf(err, errn, "invalid manifest");
		free(buf.data);
		return false;
	}
	free(buf.data);
	write_latest_system(m);
	return true;
}

static bool staged_matches(const manifest_t *m)
{
	char dev_upd[UP_PATH_BUF], meta[UP_PATH_BUF], line[256];
	struct stat st;
	char ver[32] = "", sha[65] = "";
	unsigned long long sz = 0;

	snprintf(dev_upd, sizeof dev_upd, "%s/.dev/root-update.squashfs", g_cfg.card);
	snprintf(meta, sizeof meta, "%s/.dev/root-update.meta", g_cfg.card);
	if (stat(dev_upd, &st) != 0 || (unsigned long long)st.st_size != m->size) return false;
	if (!read_first_line(meta, line, sizeof line)) return false;
	if (sscanf(line, "%31s %llu %64s", ver, &sz, sha) != 3) return false;
	return strcmp(ver, m->version) == 0 && sz == m->size && strcmp(sha, m->sha256) == 0;
}

static void record_applied_result_if_done(void)
{
	char pend[UP_PATH_BUF], dev_upd[UP_PATH_BUF], res[UP_PATH_BUF], line[128];
	char old_v[32] = "", new_v[32] = "";
	FILE *f;

	snprintf(pend, sizeof pend, "%s/pending_version", g_cfg.state_dir);
	snprintf(dev_upd, sizeof dev_upd, "%s/.dev/root-update.squashfs", g_cfg.card);
	if (access(dev_upd, F_OK) == 0) return;
	if (!read_first_line(pend, line, sizeof line)) return;
	if (sscanf(line, "%31s %31s", old_v, new_v) == 2 && strcmp(new_v, g_cfg.installed) == 0) {
		snprintf(res, sizeof res, "%s/result", g_cfg.state_dir);
		f = fopen(res, "w");
		if (f) {
			fprintf(f, "updated %s %s\n", old_v, new_v);
			fclose(f);
		}
	}
	unlink(pend);
}

static int cmd_check(void)
{
	manifest_t m;
	char err[128] = "";

	write_status("checking", "", 0, 0, 0, 0, "");
	if (!fetch_manifest(&m, err, sizeof err)) {
		write_status("error", "", 0, 0, 0, 0, err);
		return 1;
	}
	if (su_version_cmp(m.version, g_cfg.installed) <= 0) {
		write_status("uptodate", g_cfg.installed, 0, 0, 0, 0, "");
		return 0;
	}
	if (staged_matches(&m)) {
		write_status("ready", m.version, m.size, m.size, m.size, 0, "");
		return 0;
	}
	write_status("available", m.version, m.size, 0, m.size, 0, "");
	return 0;
}

static bool battery_ok(void)
{
	char buf[32];
	int cap = 100, online = 0;

	if (read_first_line("/sys/class/power_supply/axp2202-battery/capacity", buf, sizeof buf))
		cap = atoi(buf);
	if (read_first_line("/sys/class/power_supply/axp2202-usb/online", buf, sizeof buf))
		online = atoi(buf);
	return online != 0 || cap >= MIN_BATTERY_PCT;
}

typedef struct {
	manifest_t *m;
	curl_off_t base_off;
	long long last_ms;
} dl_prog_t;

static long long now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static int dl_progress_cb(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                          curl_off_t ultotal, curl_off_t ulnow)
{
	dl_prog_t *p = clientp;
	long long t = now_ms();
	unsigned long long done = (unsigned long long)(p->base_off + dlnow);
	unsigned long long tot = p->m->size;

	(void)dltotal;
	(void)ultotal;
	(void)ulnow;
	if (done > tot && tot > 0) done = tot;
	if (t - p->last_ms >= 250) {
		p->last_ms = t;
		write_status("downloading", p->m->version, tot, done, tot, 0, "");
	}
	return 0;
}

static bool verify_squashfs_and_sha256(const char *path, const manifest_t *m, char *err, size_t errn)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	struct stat st;
	unsigned char buf[65536];
	ssize_t n;
	EVP_MD_CTX *ctx;
	unsigned char md[EVP_MAX_MD_SIZE];
	unsigned int md_len = 0;
	char hex[65];

	if (fd < 0 || fstat(fd, &st) != 0) {
		if (fd >= 0) close(fd);
		snprintf(err, errn, "cannot open staged file");
		return false;
	}
	if ((unsigned long long)st.st_size != m->size) {
		close(fd);
		snprintf(err, errn, "size mismatch (%llu != %llu)",
		         (unsigned long long)st.st_size, m->size);
		return false;
	}
	if (pread(fd, buf, 4, 0) != 4 || memcmp(buf, "hsqs", 4) != 0) {
		close(fd);
		snprintf(err, errn, "invalid squashfs header");
		return false;
	}
	ctx = EVP_MD_CTX_new();
	if (!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) {
		if (ctx) EVP_MD_CTX_free(ctx);
		close(fd);
		snprintf(err, errn, "sha256 init failed");
		return false;
	}
	while ((n = read(fd, buf, sizeof buf)) > 0) {
		if (EVP_DigestUpdate(ctx, buf, (size_t)n) != 1) {
			EVP_MD_CTX_free(ctx);
			close(fd);
			snprintf(err, errn, "sha256 update failed");
			return false;
		}
	}
	close(fd);
	if (n < 0 || EVP_DigestFinal_ex(ctx, md, &md_len) != 1 || md_len != 32) {
		EVP_MD_CTX_free(ctx);
		snprintf(err, errn, "sha256 read failed");
		return false;
	}
	EVP_MD_CTX_free(ctx);
	for (unsigned i = 0; i < 32; i++)
		snprintf(hex + i * 2, 3, "%02x", md[i]);
	if (strcmp(hex, m->sha256) != 0) {
		snprintf(err, errn, "sha256 mismatch");
		return false;
	}
	return true;
}

static int cmd_download(void)
{
	manifest_t m;
	char err[128] = "", dev_dir[UP_DIR_BUF + 16], part_path[UP_PATH_BUF], part_meta[UP_PATH_BUF];
	char final_path[UP_PATH_BUF], meta_path[UP_PATH_BUF], pend_path[UP_PATH_BUF];
	struct statvfs vfs;
	struct stat st;
	curl_off_t resume_from = 0;
	FILE *fp;
	CURL *curl;
	CURLcode rc;
	long code = 0;
	dl_prog_t prog;

	if (!load_cached_manifest(&m) && !fetch_manifest(&m, err, sizeof err)) {
		write_status("error", "", 0, 0, 0, 0, err[0] ? err : "manifest missing");
		return 1;
	}
	if (su_version_cmp(m.version, g_cfg.installed) <= 0) {
		write_status("uptodate", g_cfg.installed, 0, 0, 0, 0, "");
		return 0;
	}
	if (staged_matches(&m)) {
		write_status("ready", m.version, m.size, m.size, m.size, 0, "");
		return 0;
	}
	if (!battery_ok()) {
		write_status("battery", m.version, m.size, 0, m.size, 0, "");
		return 1;
	}

	snprintf(dev_dir, sizeof dev_dir, "%s/.dev", g_cfg.card);
	if (mkdir_p(dev_dir, 0755) != 0) {
		write_status("error", m.version, m.size, 0, m.size, 0, "cannot create .dev");
		return 1;
	}
	snprintf(part_path, sizeof part_path, "%s/root-update.squashfs.part", dev_dir);
	snprintf(part_meta, sizeof part_meta, "%s/root-update.part.meta", dev_dir);
	snprintf(final_path, sizeof final_path, "%s/root-update.squashfs", dev_dir);
	snprintf(meta_path, sizeof meta_path, "%s/root-update.meta", dev_dir);

	/* Check whether existing .part matches the same version/sha256 to resume */
	char prev_sha[128] = "";
	if (stat(part_path, &st) == 0 && read_first_line(part_meta, prev_sha, sizeof prev_sha) &&
	    strcmp(prev_sha, m.sha256) == 0 && (unsigned long long)st.st_size <= m.size) {
		resume_from = (curl_off_t)st.st_size;
	} else {
		unlink(part_path);
		unlink(part_meta);
		fp = fopen(part_meta, "w");
		if (fp) {
			fprintf(fp, "%s\n", m.sha256);
			fclose(fp);
		}
	}

	if (statvfs(g_cfg.card, &vfs) == 0) {
		unsigned long long free_b = (unsigned long long)vfs.f_bavail * vfs.f_frsize;
		unsigned long long remain = m.size > (unsigned long long)resume_from
		                          ? m.size - (unsigned long long)resume_from : 0;
		unsigned long long need = remain + SPACE_MARGIN_BYTES;
		if (free_b < need) {
			write_status("space", m.version, m.size, (unsigned long long)resume_from,
			             m.size, need, "");
			return 1;
		}
	}

	if ((unsigned long long)resume_from < m.size) {
		fp = fopen(part_path, resume_from > 0 ? "ab" : "wb");
		if (!fp) {
			write_status("error", m.version, m.size, 0, m.size, 0, "cannot write .part");
			return 1;
		}
		curl = curl_easy_init();
		if (!curl) {
			fclose(fp);
			write_status("error", m.version, m.size, 0, m.size, 0, "curl init failed");
			return 1;
		}
		prog.m = &m;
		prog.base_off = resume_from;
		prog.last_ms = 0;

		char eb[CURL_ERROR_SIZE] = "";
		write_status("downloading", m.version, m.size, (unsigned long long)resume_from, m.size, 0, "");
		curl_easy_setopt(curl, CURLOPT_URL, m.url);
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
		curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
		curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
		curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, eb);
		curl_easy_setopt(curl, CURLOPT_USERAGENT, "Retronos-TG5050-OTA/1.0");
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
		if (resume_from > 0) curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, resume_from);
		curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, dl_progress_cb);
		curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &prog);
		configure_curl_tls(curl);

		rc = curl_easy_perform(curl);
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
		curl_easy_cleanup(curl);
		fflush(fp);
		fsync(fileno(fp));
		fclose(fp);

		bool http_ok = (strncmp(m.url, "http", 4) != 0) || code == 200 || code == 206;
		if (rc != CURLE_OK || !http_ok) {
			unsigned long long got = 0;
			if (stat(part_path, &st) == 0) got = (unsigned long long)st.st_size;
			snprintf(err, sizeof err, "download stopped (%s, rc=%d, http %ld)",
			         eb[0] ? eb : curl_easy_strerror(rc), (int)rc, code);
			write_status("stopped", m.version, m.size, got, m.size, 0, err);
			return 1;
		}
	}

	write_status("verifying", m.version, m.size, m.size, m.size, 0, "");
	if (!verify_squashfs_and_sha256(part_path, &m, err, sizeof err)) {
		unlink(part_path);
		unlink(part_meta);
		write_status("error", m.version, m.size, 0, m.size, 0, err);
		return 1;
	}

	if (rename(part_path, final_path) != 0) {
		write_status("error", m.version, m.size, 0, m.size, 0, "rename failed");
		return 1;
	}
	unlink(part_meta);

	fp = fopen(meta_path, "w");
	if (fp) {
		fprintf(fp, "%s %llu %s\n", m.version, m.size, m.sha256);
		fflush(fp);
		fsync(fileno(fp));
		fclose(fp);
	}
	snprintf(pend_path, sizeof pend_path, "%s/pending_version", g_cfg.state_dir);
	fp = fopen(pend_path, "w");
	if (fp) {
		fprintf(fp, "%s %s\n", g_cfg.installed, m.version);
		fflush(fp);
		fsync(fileno(fp));
		fclose(fp);
	}
	sync();
	write_status("ready", m.version, m.size, m.size, m.size, 0, "");
	return 0;
}

static int cmd_rollback(void)
{
	char p[UP_PATH_BUF];

	snprintf(p, sizeof p, "%s/.dev/root-update.squashfs", g_cfg.card);
	unlink(p);
	snprintf(p, sizeof p, "%s/.dev/root-update.meta", g_cfg.card);
	unlink(p);
	snprintf(p, sizeof p, "%s/.dev/root-update.squashfs.part", g_cfg.card);
	unlink(p);
	snprintf(p, sizeof p, "%s/pending_version", g_cfg.state_dir);
	unlink(p);
	write_status("idle", "", 0, 0, 0, 0, "");
	return 0;
}

int main(int argc, char **argv)
{
	const char *cmd = argc > 1 ? argv[1] : NULL;
	char lock_path[UP_PATH_BUF], ver_path[UP_PATH_BUF];
	int lock_fd = -1, rc = 0;

	if (!cmd || cmd[0] == '-') {
		fprintf(stderr, "usage: zyperos-update check|download|rollback|confirm|status "
		                "[--card DIR] [--device NAME] [--channel stable|test] [--source URL]\n");
		return 2;
	}

	copy_trunc(g_cfg.card, sizeof g_cfg.card, "/mnt/SDCARD");
	copy_trunc(g_cfg.device, sizeof g_cfg.device, "tg5050");
	copy_trunc(g_cfg.channel, sizeof g_cfg.channel, "stable");

	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--card") && i + 1 < argc)
			copy_trunc(g_cfg.card, sizeof g_cfg.card, argv[++i]);
		else if (!strcmp(argv[i], "--device") && i + 1 < argc)
			copy_trunc(g_cfg.device, sizeof g_cfg.device, argv[++i]);
		else if (!strcmp(argv[i], "--channel") && i + 1 < argc)
			copy_trunc(g_cfg.channel, sizeof g_cfg.channel, argv[++i]);
		else if (!strcmp(argv[i], "--source") && i + 1 < argc)
			copy_trunc(g_cfg.source_override, sizeof g_cfg.source_override, argv[++i]);
	}

	snprintf(g_cfg.state_dir, sizeof g_cfg.state_dir,
	         "%s/.userdata/%s/update", g_cfg.card, g_cfg.device);
	snprintf(g_cfg.root_dir, sizeof g_cfg.root_dir, "%s/ZyperOS", g_cfg.card);
	snprintf(ver_path, sizeof ver_path, "%s/VERSION", g_cfg.root_dir);
	if (!read_first_line(ver_path, g_cfg.installed, sizeof g_cfg.installed))
		copy_trunc(g_cfg.installed, sizeof g_cfg.installed, "1.0.0");

	if (!strcmp(cmd, "status")) {
		char sp[UP_PATH_BUF], buf[1024];
		FILE *f;
		snprintf(sp, sizeof sp, "%s/status", g_cfg.state_dir);
		f = fopen(sp, "r");
		if (f) {
			size_t r = fread(buf, 1, sizeof buf - 1, f);
			buf[r] = '\0';
			fclose(f);
			fputs(buf, stdout);
		}
		return 0;
	}

	if (mkdir_p(g_cfg.state_dir, 0755) != 0) return 2;
	snprintf(lock_path, sizeof lock_path, "%s/lock", g_cfg.state_dir);
	lock_fd = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
	if (lock_fd < 0 || flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
		if (lock_fd >= 0) close(lock_fd);
		return 3;
	}

	record_applied_result_if_done();

	if (!strcmp(cmd, "confirm")) {
		/* p4 /init verifies SquashFS before rebooting into p5; nothing extra to flip. */
		rc = 0;
	} else if (!strcmp(cmd, "rollback")) {
		rc = cmd_rollback();
	} else {
		curl_global_init(CURL_GLOBAL_DEFAULT);
		if (!strcmp(cmd, "check")) rc = cmd_check();
		else if (!strcmp(cmd, "download")) rc = cmd_download();
		else rc = 2;
		curl_global_cleanup();
	}

	close(lock_fd);
	return rc;
}
