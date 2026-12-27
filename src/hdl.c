#include <debug.h>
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

void show_hdd(void) {
  int y = scr_getY();
  if (hddCheckPresent() != 0 || hddCheckFormatted() != 0) {
    ui_draw_status_card(
        y, UI_COL_ERR, "  INTERNAL HDD", "  No APA-formatted HDD detected.",
        "  Check your Network Adapter / HDD and power-cycle the PS2.");
    scr_setXY(UI_LEFT_COL, y + 5);
    return;
  }

  t_hddInfo info;
  hddGetInfo(&info);

  uint32_t free_mb = (uint32_t)info.hddFree;
  uint32_t total_mb = (uint32_t)info.hddSize;
  uint32_t used_mb = (total_mb > free_mb) ? (total_mb - free_mb) : 0;
  int used_pct =
      total_mb > 0 ? (int)(((uint64_t)used_mb * 100ULL) / total_mb) : 0;
  if (used_pct > 100)
    used_pct = 100;

  uint32_t bar_col = UI_COL_ACCENT;
  if (used_pct >= 90)
    bar_col = UI_COL_ERR;
  else if (used_pct >= 75)
    bar_col = UI_COL_WARN;

  char free_str[24];
  char total_str[24];
  ui_fmt_size(free_mb, free_str, sizeof(free_str));
  ui_fmt_size(total_mb, total_str, sizeof(total_str));

  char cap_str[64];
  snprintf(cap_str, sizeof(cap_str), "%s free  /  %s", free_str, total_str);

  ui_draw_card_blank(y, UI_COL_ACCENT, UI_COL_CARD);
  ui_draw_card_split_row(y + 1, UI_COL_ACCENT, "INTERNAL HDD", UI_COL_ACCENT,
                         cap_str, UI_COL_TEXT, UI_COL_CARD, 2);

  /* Bar row: 1-col stripe + 2 pad + 56-col bar + 13-col readout = 72 cols. */
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y + 2);
  scr_setXY(UI_LEFT_COL, y + 2);
  scr_setbgcolor(UI_COL_ACCENT);
  scr_setfontcolor(UI_COL_ACCENT);
  scr_printf(" ");
  scr_setbgcolor(UI_COL_CARD);
  scr_setfontcolor(UI_COL_CARD);
  scr_printf("  ");
  ui_draw_progress_bar(UI_LEFT_COL + 3, y + 2, 56, used_pct, bar_col,
                       UI_COL_TRACK);
  scr_setXY(UI_LEFT_COL + 59, y + 2);
  scr_setbgcolor(UI_COL_CARD);
  scr_setfontcolor(UI_COL_MUTED);
  scr_printf("  %3d%% used  ", used_pct);
  scr_setbgcolor(UI_COL_BG);

  t_hddFilesystem fs[16];
  int n = hddGetFilesystemList(fs, 16);
  char meta[UI_CONTENT_W + 1];
  char max_str[24];
  ui_fmt_size((uint32_t)info.hddMaxPartitionSize, max_str, sizeof(max_str));
  size_t off = (size_t)snprintf(meta, sizeof(meta),
                                "  Max partition: %s   PFS (%d):", max_str, n);
  int i;
  for (i = 0; i < n && i < 3 && off + 18 < sizeof(meta); i++) {
    off += (size_t)snprintf(meta + off, sizeof(meta) - off, " %.12s%s",
                            fs[i].name, (i + 1 < n && i + 1 < 3) ? "," : "");
  }
  if (n > 3 && off + 5 < sizeof(meta))
    snprintf(meta + off, sizeof(meta) - off, " ...");
  ui_draw_card_row(y + 3, UI_COL_ACCENT, meta, UI_COL_MUTED, UI_COL_CARD);
  ui_draw_card_blank(y + 4, UI_COL_ACCENT, UI_COL_CARD);

  ui_fg(UI_COL_TEXT);
  scr_setXY(UI_LEFT_COL, y + 5);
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

static void exec_step_row(int *y, const char *label, const char *status,
                          uint32_t status_col) {
  if (*y >= UI_STATUS_ROW)
    *y = UI_BODY_ROW;
  ui_draw_card_split_row(*y, status_col, label, UI_COL_TEXT, status, status_col,
                         UI_COL_CARD, 2);
  (*y)++;
  scr_setXY(UI_LEFT_COL, *y);
}

int execute_install(const install_plan_t *plan_in) {
  /* Mutable copy: on -ENOSPC (fragmented free space) we re-plan
   * with smaller buckets and retry from scratch. */
  install_plan_t plan = *plan_in;
  char hdd_path[64];   /* hdd0:<name> */
  char create_cmd[80]; /* hdd0:<name>,,,SIZE,HDL */
  snprintf(hdd_path, sizeof(hdd_path), "hdd0:%s", plan.partition_name);

  int y = scr_getY();
  int last_err = -1;
  for (;;) {
    snprintf(create_cmd, sizeof(create_cmd), "%s,,,%s,HDL", hdd_path,
             plan.main_size_str);

    char label[64];
    char st[24];
    snprintf(label, sizeof(label), "Creating main partition (%.8s)",
             plan.main_size_str);
    exec_step_row(&y, label, "...", UI_COL_ACCENT);
    /* Use FIO_O_* (PS2 IOP-side flag values) rather than newlib's
     * POSIX O_*. They differ — FIO_O_WRONLY=0x02 vs newlib O_WRONLY=0x01
     * — and apa-hdl's ioctl2AddSub does `if (!(mode & O_WRONLY)) return
     * -EACCES;` against the FIO value, so passing newlib's bit yields
     * EACCES on HIOCADDSUB despite the partition opening fine. */
    int fd = fileXioOpen(create_cmd, FIO_O_WRONLY | FIO_O_CREAT | FIO_O_TRUNC,
                         0644);
    if (fd < 0) {
      snprintf(st, sizeof(st), "FAIL (%d)", fd);
      y--;
      exec_step_row(&y, label, st, UI_COL_ERR);
      last_err = fd;
      /* -ENOSPC: no contiguous hole for this bucket. Drop to the
       * next smaller bucket (for main + subs) and try again. */
      if (fd == -ENOSPC &&
          replan_partitions(&plan, plan.main_part_size_mb - 1) == 0) {
        exec_step_row(&y, "Fragmented space - retrying smaller buckets",
                      "RETRY", UI_COL_WARN);
        continue;
      }
      ui_fg(UI_COL_TEXT);
      return -1;
    }
    y--;
    exec_step_row(&y, label, "OK", UI_COL_OK);

    int sub_failed = 0;
    int i;
    for (i = 0; i < plan.subs_needed; i++) {
      const char *sz = plan.sub_size_strs[i];
      snprintf(label, sizeof(label), "Adding sub-partition %d/%d (%.8s)", i + 1,
               plan.subs_needed, sz);
      exec_step_row(&y, label, "...", UI_COL_ACCENT);
      int sret =
          fileXioIoctl2(fd, HIOCADDSUB, (char *)sz, strlen(sz) + 1, NULL, 0);
      if (sret < 0) {
        snprintf(st, sizeof(st), "FAIL (%d)", sret);
        y--;
        exec_step_row(&y, label, st, UI_COL_ERR);
        last_err = sret;
        sub_failed = 1;
        break;
      }
      y--;
      exec_step_row(&y, label, "OK", UI_COL_OK);
    }
    fileXioClose(fd);

    if (sub_failed) {
      fileXioRemove(hdd_path);
      if (last_err == -ENOSPC &&
          replan_partitions(&plan, plan.main_part_size_mb - 1) == 0) {
        exec_step_row(&y, "Fragmented space - retrying smaller buckets",
                      "RETRY", UI_COL_WARN);
        continue;
      }
      ui_fg(UI_COL_TEXT);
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

  exec_step_row(&y, "Formatting HDL header", "...", UI_COL_ACCENT);
  int ret = fileXioFormat("hdl0:", hdd_path, (const char *)&args, sizeof(args));
  if (ret < 0) {
    char st[24];
    snprintf(st, sizeof(st), "FAIL (%d)", ret);
    y--;
    exec_step_row(&y, "Formatting HDL header", st, UI_COL_ERR);
    ui_fg(UI_COL_TEXT);
    fileXioRemove(hdd_path);
    return -1;
  }
  y--;
  exec_step_row(&y, "Formatting HDL header", "OK", UI_COL_OK);
  ui_fg(UI_COL_TEXT);

  return 0;
}

static void draw_stream_steps(int y, int mount_st, int open_st, int iso_st,
                              int iso_parts) {
  /* st: 0 = pending, 1 = OK, -1 = FAIL */
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y);
  scr_setXY(UI_LEFT_COL, y);

  scr_setbgcolor(UI_COL_ACCENT);
  scr_setfontcolor(UI_COL_ACCENT);
  scr_printf(" ");

  scr_setbgcolor(UI_COL_CARD);
  scr_setfontcolor(UI_COL_MUTED);
  scr_printf("  Steps:   ");

  scr_setfontcolor(UI_COL_MUTED);
  scr_printf("Mount ");
  scr_setfontcolor(mount_st > 0 ? UI_COL_OK
                                : (mount_st < 0 ? UI_COL_ERR : UI_COL_DIM));
  scr_printf("%s", mount_st > 0 ? "[OK]   "
                                : (mount_st < 0 ? "[FAIL] " : "[...]  "));

  scr_setfontcolor(UI_COL_MUTED);
  scr_printf("Stream ");
  scr_setfontcolor(open_st > 0 ? UI_COL_OK
                               : (open_st < 0 ? UI_COL_ERR : UI_COL_DIM));
  scr_printf("%s", open_st > 0 ? "[OK]   "
                               : (open_st < 0 ? "[FAIL] " : "[...]  "));

  scr_setfontcolor(UI_COL_MUTED);
  scr_printf("Source ");

  char src_tok[27];
  if (iso_st > 0 && iso_parts > 1)
    snprintf(src_tok, sizeof(src_tok), "[OK %dp]", iso_parts);
  else if (iso_st > 0)
    snprintf(src_tok, sizeof(src_tok), "[OK]");
  else if (iso_st < 0)
    snprintf(src_tok, sizeof(src_tok), "[FAIL]");
  else
    snprintf(src_tok, sizeof(src_tok), "[...]");

  /* Width used so far: 1 + 11 + 6 + 7 + 7 + 7 + 7 = 46; pad to 72 (26 cols). */
  scr_setfontcolor(iso_st > 0 ? UI_COL_OK
                              : (iso_st < 0 ? UI_COL_ERR : UI_COL_DIM));
  scr_printf("%-26.26s", src_tok);
  scr_setbgcolor(UI_COL_BG);
}

static void draw_stream_progress_card(int y, uint32_t stripe, int pct,
                                      uint32_t fill_col, const char *stats) {
  char pct_str[16];
  snprintf(pct_str, sizeof(pct_str), "%3d%%", pct);

  ui_draw_card_blank(y, stripe, UI_COL_CARD);
  ui_draw_card_split_row(y + 1, stripe, "TRANSFER PROGRESS", UI_COL_MUTED,
                         pct_str, fill_col, UI_COL_CARD, 2);

  /* Bar row: 1-col stripe + 2 pad + 66-col bar + 3 pad = 72 cols. */
  scr_setbgcolor(UI_COL_BG);
  scr_clearline(y + 2);
  scr_setXY(UI_LEFT_COL, y + 2);
  scr_setbgcolor(stripe);
  scr_setfontcolor(stripe);
  scr_printf(" ");
  scr_setbgcolor(UI_COL_CARD);
  scr_setfontcolor(UI_COL_CARD);
  scr_printf("  ");
  ui_draw_progress_bar(UI_LEFT_COL + 3, y + 2, 66, pct, fill_col, UI_COL_TRACK);
  scr_setXY(UI_LEFT_COL + 69, y + 2);
  scr_setbgcolor(UI_COL_CARD);
  scr_setfontcolor(UI_COL_CARD);
  scr_printf("   ");
  scr_setbgcolor(UI_COL_BG);

  ui_draw_card_row(y + 3, stripe, stats, UI_COL_TEXT, UI_COL_CARD);
  ui_draw_card_blank(y + 4, stripe, UI_COL_CARD);
}

int stream_iso_to_partition(const install_plan_t *plan, const char *iso_path) {
  char hdd_path[64];
  snprintf(hdd_path, sizeof(hdd_path), "hdd0:%s", plan->partition_name);

  uint64_t total = (uint64_t)plan->iso_sectors_2k * 2048;
  unsigned total_mb = (unsigned)(total >> 20);
  const char *media = plan->disc_type == 0x12
                          ? "CD"
                          : (plan->layer1_start > 0 ? "DVD9" : "DVD");

  /* Fresh themed screen so the progress card never fights prior text. */
  ui_clear();
  ui_draw_header("Installing Game", plan->partition_name);
  ui_draw_title_badge(
      UI_TITLE_ROW,
      plan->volume_id[0] ? plan->volume_id : plan->partition_name, UI_COL_TEXT,
      media, UI_COL_BG, UI_COL_ACCENT);

  static const ui_key_hint_t keys[] = {
      {"/\\", "Cancel & remove partial game", UI_COL_KEY_TRI},
  };
  ui_draw_footer_keys(keys, 1);

  char short_iso[56];
  ui_short_path(iso_path, short_iso, sizeof(short_iso));
  char src_line[UI_CONTENT_W + 1];
  snprintf(src_line, sizeof(src_line), "  Source:  %.54s", short_iso);

  char total_sz[24];
  ui_fmt_size((uint32_t)total_mb, total_sz, sizeof(total_sz));
  char size_line[96];
  snprintf(size_line, sizeof(size_line),
           "  Size:    %s (%u MB)   Est. ~%u min over USB 1.1", total_sz,
           total_mb, (total_mb + 59) / 60);

  ui_draw_card_blank(UI_BODY_ROW, UI_COL_ACCENT, UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 1, UI_COL_ACCENT, src_line, UI_COL_TEXT,
                   UI_COL_CARD);
  ui_draw_card_row(UI_BODY_ROW + 2, UI_COL_ACCENT, size_line, UI_COL_MUTED,
                   UI_COL_CARD);
  draw_stream_steps(UI_BODY_ROW + 3, 0, 0, 0, 0);
  ui_draw_card_blank(UI_BODY_ROW + 4, UI_COL_ACCENT, UI_COL_CARD);

  ui_draw_split_row(
      UI_STATUS_ROW,
      "Keep the PS2 powered on and USB stick connected during copy.",
      UI_COL_DIM, "", UI_COL_BG, UI_COL_BG, 0);

  const int msg_y = UI_BODY_ROW + 13;
  int ret = fileXioMount("hdl0:", hdd_path, FIO_MT_RDWR);
  if (ret < 0) {
    draw_stream_steps(UI_BODY_ROW + 3, -1, 0, 0, 0);
    char emsg[UI_CONTENT_W + 1];
    snprintf(emsg, sizeof(emsg), "  Failed to mount HDL partition (code %d).",
             ret);
    ui_draw_card_row(msg_y, UI_COL_ERR, emsg, UI_COL_ERR, UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    return -1;
  }
  draw_stream_steps(UI_BODY_ROW + 3, 1, 0, 0, 0);

  int hdl_fd = fileXioOpen("hdl0:", FIO_O_RDWR);
  if (hdl_fd < 0) {
    draw_stream_steps(UI_BODY_ROW + 3, 1, -1, 0, 0);
    char emsg[UI_CONTENT_W + 1];
    snprintf(emsg, sizeof(emsg), "  Failed to open HDL stream (code %d).",
             hdl_fd);
    ui_draw_card_row(msg_y, UI_COL_ERR, emsg, UI_COL_ERR, UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    fileXioUmount("hdl0:");
    return -1;
  }
  draw_stream_steps(UI_BODY_ROW + 3, 1, 1, 0, 0);

  iso_file_t iso;
  if (iso_file_open(&iso, iso_path) < 0) {
    draw_stream_steps(UI_BODY_ROW + 3, 1, 1, -1, 0);
    ui_draw_card_row(msg_y, UI_COL_ERR, "  Failed to open source ISO file.",
                     UI_COL_ERR, UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    fileXioClose(hdl_fd);
    fileXioUmount("hdl0:");
    return -1;
  }
  draw_stream_steps(UI_BODY_ROW + 3, 1, 1, 1, iso.parts);

  /* 1 MB chunks: a sweet spot between USB-1.1 throughput
   * (~1 MB/s) and EE RAM. */
  static uint8_t buf[1024 * 1024] __attribute__((aligned(64)));

  uint64_t written = 0;
  int last_pct = -1;
  time_t last_render = 0;
  time_t start_t = time(NULL);
  const int card_y = UI_BODY_ROW + 6;
  int cancelled = 0;
  char last_stats[128];
  snprintf(last_stats, sizeof(last_stats),
           "  0 / %u MB    -- MB/s    Elapsed 0:00    ETA --:--", total_mb);
  draw_stream_progress_card(card_y, UI_COL_ACCENT, 0, UI_COL_ACCENT,
                            last_stats);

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
      char emsg[UI_CONTENT_W + 1];
      snprintf(emsg, sizeof(emsg), "  Read error at %u MB (code %d).",
               (unsigned)(written >> 20), got);
      ui_draw_card_row(msg_y, UI_COL_ERR, emsg, UI_COL_ERR, UI_COL_CARD);
      break;
    }
    int wrote = fileXioWrite(hdl_fd, buf, got);
    if (wrote != got) {
      char emsg[UI_CONTENT_W + 1];
      snprintf(emsg, sizeof(emsg), "  Write error at %u MB (%d/%d).",
               (unsigned)(written >> 20), wrote, got);
      ui_draw_card_row(msg_y, UI_COL_ERR, emsg, UI_COL_ERR, UI_COL_CARD);
      break;
    }
    written += wrote;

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

      char el_str[16];
      char eta_str[16];
      ui_fmt_time((unsigned)elapsed, el_str, sizeof(el_str));
      ui_fmt_time(eta, eta_str, sizeof(eta_str));

      snprintf(last_stats, sizeof(last_stats),
               "  %u / %u MB    %u.%u MB/s    Elapsed %s    ETA %s",
               (unsigned)(written >> 20), total_mb, mbps10 / 10, mbps10 % 10,
               el_str, eta_str);
      draw_stream_progress_card(card_y, UI_COL_ACCENT, pct, UI_COL_OK,
                                last_stats);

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

  if (cancelled) {
    int pct = total > 0 ? (int)((written * 100) / total) : 0;
    draw_stream_progress_card(card_y, UI_COL_WARN, pct, UI_COL_WARN,
                              last_stats);
    char cmsg[96];
    snprintf(cmsg, sizeof(cmsg),
             "  Cancelled at %u / %u MB - removing partial game...",
             (unsigned)(written >> 20), total_mb);
    ui_draw_card_row(msg_y, UI_COL_WARN, cmsg, UI_COL_WARN, UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    scr_setXY(UI_LEFT_COL, msg_y + 1);
    return STREAM_CANCELLED;
  }
  if (written == total) {
    time_t elapsed = time(NULL) - start_t;
    char el_str[16];
    ui_fmt_time((unsigned)elapsed, el_str, sizeof(el_str));
    draw_stream_progress_card(card_y, UI_COL_OK, 100, UI_COL_OK, last_stats);
    char okmsg[UI_CONTENT_W + 1];
    snprintf(okmsg, sizeof(okmsg),
             "  Complete in %s - ready to launch via OPL.", el_str);
    ui_draw_card_row(msg_y, UI_COL_OK, okmsg, UI_COL_OK, UI_COL_CARD);
    ui_fg(UI_COL_TEXT);
    scr_setXY(UI_LEFT_COL, msg_y + 1);
    return STREAM_OK;
  }

  int pct = total > 0 ? (int)((written * 100) / total) : 0;
  draw_stream_progress_card(card_y, UI_COL_ERR, pct, UI_COL_ERR, last_stats);
  char fmsg[UI_CONTENT_W + 1];
  snprintf(fmsg, sizeof(fmsg), "  Install incomplete: %u / %u MB written.",
           (unsigned)(written >> 20), total_mb);
  ui_draw_card_row(msg_y + 1, UI_COL_ERR, fmsg, UI_COL_ERR, UI_COL_CARD);
  ui_fg(UI_COL_TEXT);
  scr_setXY(UI_LEFT_COL, msg_y + 2);
  return STREAM_ERROR;
}
