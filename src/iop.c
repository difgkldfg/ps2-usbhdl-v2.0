#include <debug.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <kernel.h>
#include <libpwroff.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdio.h>
#include <string.h>

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>

#include "iop.h"
#include "ui.h"

extern unsigned char iomanX_irx[];
extern unsigned int size_iomanX_irx;
extern unsigned char fileXio_irx[];
extern unsigned int size_fileXio_irx;
extern unsigned char poweroff_irx[];
extern unsigned int size_poweroff_irx;
extern unsigned char ps2dev9_irx[];
extern unsigned int size_ps2dev9_irx;
extern unsigned char ps2atad_irx[];
extern unsigned int size_ps2atad_irx;
extern unsigned char ps2hdd_hdl_irx[];
extern unsigned int size_ps2hdd_hdl_irx;
extern unsigned char hdlfs_irx[];
extern unsigned int size_hdlfs_irx;
extern unsigned char usbd_irx[];
extern unsigned int size_usbd_irx;
extern unsigned char bdm_irx[];
extern unsigned int size_bdm_irx;
extern unsigned char bdmfs_fatfs_irx[];
extern unsigned int size_bdmfs_fatfs_irx;
extern unsigned char usbmass_bd_irx[];
extern unsigned int size_usbmass_bd_irx;
extern unsigned char sio2man_irx[];
extern unsigned int size_sio2man_irx;
extern unsigned char padman_irx[];
extern unsigned int size_padman_irx;

/* ps2hdd-hdl.irx wants -o N -n N (max open files, max mounts) as a
 * null-separated argv blob. Values match HDLGameInstaller's loader. */
static const char ps2hdd_args[] = "-o"
                                  "\0"
                                  "4"
                                  "\0"
                                  "-n"
                                  "\0"
                                  "128";

#define IOP_TOTAL_MODULES 13
#define IOP_PROG_LABEL_ROW 13
#define IOP_PROG_BAR_ROW 14
#define IOP_ERR_START_ROW 16

static void draw_boot_step(int step, const char *label) {
  char count[32];
  int pct = (step * 100) / IOP_TOTAL_MODULES;
  snprintf(count, sizeof(count), "%d / %d", step, IOP_TOTAL_MODULES);
  ui_draw_split_row(IOP_PROG_LABEL_ROW, label, UI_COL_MUTED, count,
                    UI_COL_ACCENT, UI_COL_BG, 0);
  ui_draw_progress_bar(UI_LEFT_COL, IOP_PROG_BAR_ROW, UI_CONTENT_W, pct,
                       UI_COL_ACCENT, UI_COL_TRACK);
}

/* Returns 0 on success, -1 on failure. Prints failures cleanly in the
 * reserved diagnostic area beneath the boot progress bar. */
static int load_irx(const char *label, void *data, unsigned int size,
                    int arg_len, const char *args, int *err_row) {
  int rv = -1;
  int ret = SifExecModuleBuffer(data, size, arg_len, args, &rv);
  if (ret < 0 || rv != 0) {
    if (*err_row < UI_STATUS_ROW) {
      char msg[UI_CONTENT_W + 1];
      snprintf(msg, sizeof(msg), "FAIL  %-14s  (ret=%d rv=%d)", label, ret, rv);
      ui_draw_card_row(*err_row, UI_COL_ERR, msg, UI_COL_ERR, UI_COL_CARD);
      (*err_row)++;
    }
    return -1;
  }
  return 0;
}

int boot_iop_with_modules(void) {
  int err_row = IOP_ERR_START_ROW;

  draw_boot_step(0, "Resetting I/O processor...");
  SifInitRpc(0);

  /* Reset the IOP for a clean module set. */
  while (!SifIopReset("", 0)) {
  }
  while (!SifIopSync()) {
  }
  SifInitRpc(0);
  SifLoadFileInit();
  SifInitIopHeap();

  /* Required so SifExecModuleBuffer actually starts the modules. */
  sbv_patch_enable_lmb();
  sbv_patch_disable_prefix_check();

  int fails = 0;
  int step = 0;

  draw_boot_step(step, "Loading core I/O drivers...");
  fails +=
      load_irx("iomanX", iomanX_irx, size_iomanX_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading core I/O drivers...");
  fails +=
      load_irx("fileXio", fileXio_irx, size_fileXio_irx, 0, NULL, &err_row) < 0;
  fileXioInit();
  draw_boot_step(++step, "Loading power management...");
  fails += load_irx("poweroff", poweroff_irx, size_poweroff_irx, 0, NULL,
                    &err_row) < 0;
  poweroffInit();

  draw_boot_step(++step, "Loading HDD & HDLFS drivers...");
  fails +=
      load_irx("ps2dev9", ps2dev9_irx, size_ps2dev9_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading HDD & HDLFS drivers...");
  fails +=
      load_irx("ps2atad", ps2atad_irx, size_ps2atad_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading HDD & HDLFS drivers...");
  fails += load_irx("ps2hdd-hdl", ps2hdd_hdl_irx, size_ps2hdd_hdl_irx,
                    sizeof(ps2hdd_args), ps2hdd_args, &err_row) < 0;
  draw_boot_step(++step, "Loading HDD & HDLFS drivers...");
  fails += load_irx("hdlfs", hdlfs_irx, size_hdlfs_irx, 0, NULL, &err_row) < 0;

  draw_boot_step(++step, "Loading USB mass-storage drivers...");
  fails += load_irx("usbd", usbd_irx, size_usbd_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading USB mass-storage drivers...");
  fails += load_irx("bdm", bdm_irx, size_bdm_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading USB mass-storage drivers...");
  fails += load_irx("bdmfs_fatfs", bdmfs_fatfs_irx, size_bdmfs_fatfs_irx, 0,
                    NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading USB mass-storage drivers...");
  fails += load_irx("usbmass_bd", usbmass_bd_irx, size_usbmass_bd_irx, 0, NULL,
                    &err_row) < 0;

  draw_boot_step(++step, "Loading DualShock 2 controller drivers...");
  fails +=
      load_irx("sio2man", sio2man_irx, size_sio2man_irx, 0, NULL, &err_row) < 0;
  draw_boot_step(++step, "Loading DualShock 2 controller drivers...");
  fails +=
      load_irx("padman", padman_irx, size_padman_irx, 0, NULL, &err_row) < 0;
  step++;

  if (fails == 0) {
    ui_draw_split_row(IOP_PROG_LABEL_ROW, "System modules ready", UI_COL_OK,
                      "13 / 13", UI_COL_OK, UI_COL_BG, 0);
    ui_draw_progress_bar(UI_LEFT_COL, IOP_PROG_BAR_ROW, UI_CONTENT_W, 100,
                         UI_COL_OK, UI_COL_TRACK);
  } else {
    char msg[40];
    snprintf(msg, sizeof(msg), "%d failed", fails);
    ui_draw_split_row(IOP_PROG_LABEL_ROW, "System module initialization failed",
                      UI_COL_ERR, msg, UI_COL_ERR, UI_COL_BG, 0);
    ui_draw_progress_bar(UI_LEFT_COL, IOP_PROG_BAR_ROW, UI_CONTENT_W, 100,
                         UI_COL_ERR, UI_COL_TRACK);
  }
  ui_fg(UI_COL_TEXT);
  return fails == 0 ? 0 : -1;
}
