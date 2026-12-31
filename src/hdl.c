#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>
#include <hdd-ioctl.h>
#include <io_common.h>
#include <libhdd.h>

#include "hdl.h"
#include "ui.h"

/* APA header flags value for sub-partitions (see apa-hdl / hdlfs). */
#define HDL_APA_FLAG_SUB 0x0001u

/* Mirror of HDLGameInstaller's hdlfs/hdlfs.h struct HDLFS_FormatArgs.
 * Passed to fileXioFormat("hdl0:", partname, &args, sizeof(args))
 * after the partition has been created. Layout must match exactly
 * — wrong padding here = wrong on-disk header. */
#define HDLFS_GAME_TITLE_LEN 160
#define HDLFS_STARTUP_PTH_LEN 60

struct HDLFS_FormatArgs {
  uint8_t CompatFlags;
  uint8_t DiscType; /* 0x12 = CD, 0x14 = DVD */
  uint8_t TRType;
  uint8_t TRMode;
  uint32_t NumSectors;  /* total 2 KB sectors of disc data */
  uint32_t Layer1Start; /* sector offset of layer 1 for DVD9 */
  char GameTitle[HDLFS_GAME_TITLE_LEN];
  char StartupPath[HDLFS_STARTUP_PTH_LEN];
};

void hdd_fill_ui_info(ui_hdd_info_t *out) {
  memset(out, 0, sizeof(*out));
  if (hddCheckPresent() != 0 || hddCheckFormatted() != 0)
    return;

  t_hddInfo info;
  hddGetInfo(&info);
  out->present = 1;
  out->free_mb = (uint32_t)info.hddFree;
  out->total_mb = (uint32_t)info.hddSize;
  out->max_part_mb = (uint32_t)info.hddMaxPartitionSize;

  t_hddFilesystem fs[16];
  int n = hddGetFilesystemList(fs, 16);
  out->pfs_count = n > 0 ? n : 0;
  if (out->pfs_count == 0) {
    snprintf(out->pfs_summary, sizeof(out->pfs_summary), "none");
    return;
  }

  size_t off = 0;
  int i;
  for (i = 0; i < n && i < 3 && off + 16 < sizeof(out->pfs_summary); i++) {
    off += (size_t)snprintf(out->pfs_summary + off,
                            sizeof(out->pfs_summary) - off, "%s%.12s",
                            i > 0 ? ", " : "", fs[i].name);
  }
  if (n > 3 && off + 5 < sizeof(out->pfs_summary))
    snprintf(out->pfs_summary + off, sizeof(out->pfs_summary) - off, " ...");
}

int hdd_get_free_mb(uint32_t *free_mb, uint32_t *total_mb) {
  if (hddCheckPresent() != 0 || hddCheckFormatted() != 0)
    return -1;
  t_hddInfo info;
  hddGetInfo(&info);
  if (free_mb)
    *free_mb = (uint32_t)info.hddFree;
  if (total_mb)
    *total_mb = (uint32_t)info.hddSize;
  return 0;
}

uint32_t hdd_get_max_partition_size_mb(void) {
  if (hddCheckPresent() != 0 || hddCheckFormatted() != 0)
    return 0;
  t_hddInfo info;
  hddGetInfo(&info);
  return (uint32_t)info.hddMaxPartitionSize;
}

int partition_total_mb(const char *target) {
  int dd = fileXioDopen("hdd0:");
  if (dd < 0)
    return -1;

  iox_dirent_t de;
  uint32_t total_mb = 0;
  while (fileXioDread(dd, &de) > 0) {
    /* Sub-partitions are listed under their main partition's name
     * with the same stat.mode, so this sums main + all subs. */
    if (strcmp(de.name, target) == 0)
      total_mb += (uint32_t)(de.stat.size / 2048);
  }
  fileXioDclose(dd);
  return (int)total_mb;
}

int partition_exists(const char *target) {
  int dd = fileXioDopen("hdd0:");
  if (dd < 0)
    return -1;

  iox_dirent_t de;
  int found = 0;
  while (fileXioDread(dd, &de) > 0) {
    if (strcmp(de.name, target) == 0) {
      found = (de.stat.mode == APA_TYPE_HDL) ? 1 : 2;
      break;
    }
  }
  fileXioDclose(dd);
  return found;
}

int partition_remove(const char *target) {
  char hdd_path[64];
  snprintf(hdd_path, sizeof(hdd_path), "hdd0:%s", target);
  return fileXioRemove(hdd_path);
}

int list_hdl_partitions(char names[][33], uint32_t sizes_mb[], int max,
                        int *truncated) {
  if (truncated)
    *truncated = 0;
  if (max <= 0)
    return 0;

  int dd = fileXioDopen("hdd0:");
  if (dd < 0)
    return -1;

  /* Pass 1: collect main HDL partitions (skip sub-partitions so
   * entries are never duplicated). Sum raw 512-byte sectors first
   * and convert to MiB after pass 2 to avoid truncation errors. */
  uint64_t sectors[MAX_PARTS];
  int cap = max < MAX_PARTS ? max : MAX_PARTS;
  iox_dirent_t de;
  int n = 0;
  while (fileXioDread(dd, &de) > 0) {
    if (de.stat.mode != APA_TYPE_HDL)
      continue;
    if (de.stat.attr & HDL_APA_FLAG_SUB)
      continue;
    if (n >= cap) {
      if (truncated)
        *truncated = 1;
      continue;
    }
    /* APA names cap at 32 chars; copy with explicit null. */
    memcpy(names[n], de.name, 32);
    names[n][32] = 0;
    sectors[n] = (uint64_t)de.stat.size;
    n++;
  }
  fileXioDclose(dd);

  /* Pass 2: fold sub-partition sizes into their owning main
   * partition regardless of directory entry order. */
  if (n > 0) {
    dd = fileXioDopen("hdd0:");
    if (dd < 0)
      return -1;
    while (fileXioDread(dd, &de) > 0) {
      if (de.stat.mode != APA_TYPE_HDL)
        continue;
      if (!(de.stat.attr & HDL_APA_FLAG_SUB))
        continue;
      int i;
      for (i = 0; i < n; i++) {
        if (strcmp(de.name, names[i]) == 0) {
          sectors[i] += (uint64_t)de.stat.size;
          break;
        }
      }
    }
    fileXioDclose(dd);
  }

  int i;
  for (i = 0; i < n; i++)
    sizes_mb[i] = (uint32_t)(sectors[i] / 2048);
  return n;
}

static int prep_add_step(ui_prep_step_t *steps, int *count, const char *label,
                         const char *status, ui_tone_t tone) {
  int idx = *count;
  if (idx >= UI_MAX_PREP_STEPS) {
    idx = UI_MAX_PREP_STEPS - 1;
  } else {
    (*count)++;
  }
  snprintf(steps[idx].label, sizeof(steps[idx].label), "%.63s", label);
  snprintf(steps[idx].status, sizeof(steps[idx].status), "%.19s", status);
  steps[idx].tone = tone;
  return idx;
}

static void prep_set_step(ui_prep_step_t *steps, int idx, const char *status,
                          ui_tone_t tone) {
  snprintf(steps[idx].status, sizeof(steps[idx].status), "%.19s", status);
  steps[idx].tone = tone;
}

int execute_install(const install_plan_t *plan_in, const char *section) {
  /* Mutable copy: on -ENOSPC (fragmented free space) we re-plan
   * with smaller buckets and retry from scratch. */
  install_plan_t plan = *plan_in;
  char hdd_path[64];   /* hdd0:<name> */
  char create_cmd[80]; /* hdd0:<name>,,,SIZE,HDL */
  snprintf(hdd_path, sizeof(hdd_path), "hdd0:%s", plan.partition_name);

  ui_prep_step_t steps[UI_MAX_PREP_STEPS];
  int step_count = 0;
  int last_err = -1;

  for (;;) {
    snprintf(create_cmd, sizeof(create_cmd), "%s,,,%s,HDL", hdd_path,
             plan.main_size_str);

    char label[64];
    char st[20];
    snprintf(label, sizeof(label), "Creating main partition (%.8s)",
             plan.main_size_str);
    int si = prep_add_step(steps, &step_count, label, "...", UI_TONE_ACCENT);
    ui_prep_render(section, plan.partition_name, steps, step_count);

    /* Use FIO_O_* (PS2 IOP-side flag values) rather than newlib's
     * POSIX O_*. They differ — FIO_O_WRONLY=0x02 vs newlib O_WRONLY=0x01
     * — and apa-hdl's ioctl2AddSub does `if (!(mode & O_WRONLY)) return
     * -EACCES;` against the FIO value, so passing newlib's bit yields
     * EACCES on HIOCADDSUB despite the partition opening fine. */
    int fd = fileXioOpen(create_cmd, FIO_O_WRONLY | FIO_O_CREAT | FIO_O_TRUNC,
                         0644);
    if (fd < 0) {
      snprintf(st, sizeof(st), "FAIL %d", fd);
      prep_set_step(steps, si, st, UI_TONE_ERR);
      ui_prep_render(section, plan.partition_name, steps, step_count);
      last_err = fd;
      /* -ENOSPC: no contiguous hole for this bucket. Drop to the
       * next smaller bucket (for main + subs) and try again. */
      if (fd == -ENOSPC &&
          replan_partitions(&plan, plan.main_part_size_mb - 1) == 0) {
        prep_add_step(steps, &step_count,
                      "Fragmented space - trying smaller buckets", "RETRY",
                      UI_TONE_WARN);
        ui_prep_render(section, plan.partition_name, steps, step_count);
        continue;
      }
      delay_ms(900);
      return -1;
    }
    prep_set_step(steps, si, "OK", UI_TONE_OK);
    ui_prep_render(section, plan.partition_name, steps, step_count);

    int sub_failed = 0;
    int i;
    for (i = 0; i < plan.subs_needed; i++) {
      const char *sz = plan.sub_size_strs[i];
      snprintf(label, sizeof(label), "Adding sub-partition %d/%d (%.8s)", i + 1,
               plan.subs_needed, sz);
      int sub_i =
          prep_add_step(steps, &step_count, label, "...", UI_TONE_ACCENT);
      ui_prep_render(section, plan.partition_name, steps, step_count);

      int sret =
          fileXioIoctl2(fd, HIOCADDSUB, (char *)sz, strlen(sz) + 1, NULL, 0);
      if (sret < 0) {
        snprintf(st, sizeof(st), "FAIL %d", sret);
        prep_set_step(steps, sub_i, st, UI_TONE_ERR);
        ui_prep_render(section, plan.partition_name, steps, step_count);
        last_err = sret;
        sub_failed = 1;
        break;
      }
      prep_set_step(steps, sub_i, "OK", UI_TONE_OK);
      ui_prep_render(section, plan.partition_name, steps, step_count);
    }
    fileXioClose(fd);

    if (sub_failed) {
      fileXioRemove(hdd_path);
      if (last_err == -ENOSPC &&
          replan_partitions(&plan, plan.main_part_size_mb - 1) == 0) {
        prep_add_step(steps, &step_count,
                      "Fragmented space - trying smaller buckets", "RETRY",
                      UI_TONE_WARN);
        ui_prep_render(section, plan.partition_name, steps, step_count);
        continue;
      }
      delay_ms(900);
      return -1;
    }
    break;
  }

  struct HDLFS_FormatArgs args;
  memset(&args, 0, sizeof(args));
  args.DiscType = plan.disc_type;
  args.NumSectors = plan.iso_sectors_2k;
  args.Layer1Start = plan.layer1_start;
  strncpy(args.GameTitle, plan.volume_id, sizeof(args.GameTitle) - 1);
  strncpy(args.StartupPath, plan.startup_id, sizeof(args.StartupPath) - 1);

  int fi = prep_add_step(steps, &step_count, "Formatting HDL header", "...",
                         UI_TONE_ACCENT);
  ui_prep_render(section, plan.partition_name, steps, step_count);

  int ret = fileXioFormat("hdl0:", hdd_path, (const char *)&args, sizeof(args));
  if (ret < 0) {
    char st[20];
    snprintf(st, sizeof(st), "FAIL %d", ret);
    prep_set_step(steps, fi, st, UI_TONE_ERR);
    ui_prep_render(section, plan.partition_name, steps, step_count);
    fileXioRemove(hdd_path);
    delay_ms(900);
    return -1;
  }
  prep_set_step(steps, fi, "OK", UI_TONE_OK);
  ui_prep_render(section, plan.partition_name, steps, step_count);
  return 0;
}

int stream_iso_to_partition(const install_plan_t *plan, const char *iso_path) {
  char hdd_path[64];
  snprintf(hdd_path, sizeof(hdd_path), "hdd0:%s", plan->partition_name);

  uint64_t total = (uint64_t)plan->iso_sectors_2k * 2048;
  unsigned total_mb = (unsigned)(total >> 20);
  const char *media = plan->disc_type == 0x12
                          ? "CD"
                          : (plan->layer1_start > 0 ? "DVD9" : "DVD");

  char speed_str[24] = "-- MB/s";
  char el_str[16] = "0:00";
  char eta_str[16] = "--:--";
  char status_msg[96] = "";

  ui_stream_view_t view;
  memset(&view, 0, sizeof(view));
  view.partition_name = plan->partition_name;
  view.title = plan->volume_id;
  view.media = media;
  view.iso_path = iso_path;
  view.total_mb = total_mb;
  view.speed_str = speed_str;
  view.elapsed_str = el_str;
  view.eta_str = eta_str;
  view.status_msg = status_msg;
  view.status_tone = UI_TONE_ACCENT;

  ui_stream_render(&view);

  int ret = fileXioMount("hdl0:", hdd_path, FIO_MT_RDWR);
  if (ret < 0) {
    view.mount_st = -1;
    view.status_tone = UI_TONE_ERR;
    snprintf(status_msg, sizeof(status_msg),
             "Failed to mount HDL partition (code %d).", ret);
    ui_stream_render(&view);
    delay_ms(1200);
    return STREAM_ERROR;
  }
  view.mount_st = 1;
  ui_stream_render(&view);

  int hdl_fd = fileXioOpen("hdl0:", FIO_O_RDWR);
  if (hdl_fd < 0) {
    view.open_st = -1;
    view.status_tone = UI_TONE_ERR;
    snprintf(status_msg, sizeof(status_msg),
             "Failed to open HDL stream (code %d).", hdl_fd);
    ui_stream_render(&view);
    fileXioUmount("hdl0:");
    delay_ms(1200);
    return STREAM_ERROR;
  }
  view.open_st = 1;
  ui_stream_render(&view);

  iso_file_t iso;
  if (iso_file_open(&iso, iso_path) < 0) {
    view.iso_st = -1;
    view.status_tone = UI_TONE_ERR;
    snprintf(status_msg, sizeof(status_msg),
             "Failed to open source ISO file.");
    ui_stream_render(&view);
    fileXioClose(hdl_fd);
    fileXioUmount("hdl0:");
    delay_ms(1200);
    return STREAM_ERROR;
  }
  view.iso_st = 1;
  view.iso_parts = iso.parts;
  ui_stream_render(&view);

  /* 1 MB chunks: a sweet spot between USB-1.1 throughput
   * (~1 MB/s) and EE RAM. */
  static uint8_t buf[1024 * 1024] __attribute__((aligned(64)));

  uint64_t written = 0;
  int last_pct = -1;
  time_t last_render = 0;
  time_t start_t = time(NULL);
  int cancelled = 0;

  ui_cancel_reset();
  while (written < total) {
    if (ui_poll_cancel()) {
      cancelled = 1;
      break;
    }
    uint32_t want = (total - written > sizeof(buf))
                        ? (uint32_t)sizeof(buf)
                        : (uint32_t)(total - written);
    int got = iso_file_read(&iso, buf, want);
    if (got <= 0) {
      view.status_tone = UI_TONE_ERR;
      snprintf(status_msg, sizeof(status_msg),
               "Read error at %u MB (code %d).", (unsigned)(written >> 20),
               got);
      break;
    }
    int wrote = fileXioWrite(hdl_fd, buf, got);
    if (wrote != got) {
      view.status_tone = UI_TONE_ERR;
      snprintf(status_msg, sizeof(status_msg),
               "Write error at %u MB (%d/%d).", (unsigned)(written >> 20),
               wrote, got);
      break;
    }
    written += (uint64_t)wrote;

    int pct = (int)((written * 100) / total);
    time_t now = time(NULL);
    if (pct != last_pct || now != last_render) {
      time_t elapsed = now - start_t;
      unsigned eta = 0;
      unsigned mbps10 = 0; /* MB/s x 10 */
      if (elapsed > 0 && written > 0) {
        uint64_t remaining = total - written;
        eta = (unsigned)((remaining * (uint64_t)elapsed) / written);
        mbps10 = (unsigned)((written * 10ULL) >> 20) / (unsigned)elapsed;
      }

      ui_fmt_time((unsigned)elapsed, el_str, sizeof(el_str));
      ui_fmt_time(eta, eta_str, sizeof(eta_str));
      snprintf(speed_str, sizeof(speed_str), "%u.%u MB/s", mbps10 / 10,
               mbps10 % 10);

      view.written_mb = (unsigned)(written >> 20);
      view.pct = pct;
      ui_stream_render(&view);

      last_pct = pct;
      last_render = now;
    }
    if (ui_poll_cancel()) {
      cancelled = 1;
      break;
    }
  }

  iso_file_close(&iso);
  fileXioClose(hdl_fd);
  fileXioUmount("hdl0:");

  view.written_mb = (unsigned)(written >> 20);
  view.pct = total > 0 ? (int)((written * 100) / total) : 0;

  if (cancelled) {
    view.status_tone = UI_TONE_WARN;
    snprintf(status_msg, sizeof(status_msg),
             "Cancelled at %u / %u MB - removing partial game...",
             (unsigned)(written >> 20), total_mb);
    ui_stream_render(&view);
    delay_ms(500);
    return STREAM_CANCELLED;
  }
  if (written == total) {
    time_t elapsed = time(NULL) - start_t;
    ui_fmt_time((unsigned)elapsed, el_str, sizeof(el_str));
    view.pct = 100;
    view.status_tone = UI_TONE_OK;
    snprintf(status_msg, sizeof(status_msg),
             "Complete in %s - ready to launch via OPL.", el_str);
    ui_stream_render(&view);
    delay_ms(700);
    return STREAM_OK;
  }

  view.status_tone = UI_TONE_ERR;
  if (status_msg[0] == '\0') {
    snprintf(status_msg, sizeof(status_msg),
             "Install incomplete: %u / %u MB written.",
             (unsigned)(written >> 20), total_mb);
  }
  ui_stream_render(&view);
  delay_ms(1200);
  return STREAM_ERROR;
}
