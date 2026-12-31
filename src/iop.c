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
#define IOP_MAX_ERR_LINES 4

static char err_bufs[IOP_MAX_ERR_LINES][80];
static const char *err_ptrs[IOP_MAX_ERR_LINES];
static int err_count = 0;

/* Returns 0 on success, -1 on failure. Records any failure message for
 * display inside the boot splash alert stack. */
static int load_irx(const char *label, void *data, unsigned int size,
                    int arg_len, const char *args) {
  int rv = -1;
  int ret = SifExecModuleBuffer(data, size, arg_len, args, &rv);
  if (ret < 0 || rv != 0) {
    if (err_count < IOP_MAX_ERR_LINES) {
      snprintf(err_bufs[err_count], sizeof(err_bufs[err_count]),
               "FAIL  %-14s  (ret=%d rv=%d)", label, ret, rv);
      err_ptrs[err_count] = err_bufs[err_count];
      err_count++;
    }
    return -1;
  }
  return 0;
}

int boot_iop_with_modules(void) {
  err_count = 0;

  ui_boot_render(0, IOP_TOTAL_MODULES, "Resetting I/O processor...",
                 UI_TONE_ACCENT, err_ptrs, err_count,
                 "Please wait - initializing PlayStation 2 hardware...");
  SifInitRpc(0);

  /* Reset the IOP for a clean module set. */
  while (!SifIopReset("", 0)) {
  }
  while (!SifIopSync()) {
  }
  /* Let the freshly reset IOP settle before starting RPC servers. */
  delay_ms(200);
  SifInitRpc(0);
  SifLoadFileInit();
  SifInitIopHeap();

  /* Required so SifExecModuleBuffer actually starts the modules. */
  sbv_patch_enable_lmb();
  sbv_patch_disable_prefix_check();

  int fails = 0;

  ui_boot_render(1, IOP_TOTAL_MODULES, "Loading core I/O drivers...",
                 UI_TONE_ACCENT, err_ptrs, err_count, NULL);
  fails += load_irx("iomanX", iomanX_irx, size_iomanX_irx, 0, NULL) < 0;
  fails += load_irx("fileXio", fileXio_irx, size_fileXio_irx, 0, NULL) < 0;
  fileXioInit();
  fails += load_irx("poweroff", poweroff_irx, size_poweroff_irx, 0, NULL) < 0;
  poweroffInit();

  ui_boot_render(4, IOP_TOTAL_MODULES, "Loading HDD & HDLFS drivers...",
                 UI_TONE_ACCENT, err_ptrs, err_count, NULL);
  fails += load_irx("ps2dev9", ps2dev9_irx, size_ps2dev9_irx, 0, NULL) < 0;
  fails += load_irx("ps2atad", ps2atad_irx, size_ps2atad_irx, 0, NULL) < 0;
  fails += load_irx("ps2hdd-hdl", ps2hdd_hdl_irx, size_ps2hdd_hdl_irx,
                    sizeof(ps2hdd_args), ps2hdd_args) < 0;
  fails += load_irx("hdlfs", hdlfs_irx, size_hdlfs_irx, 0, NULL) < 0;

  ui_boot_render(8, IOP_TOTAL_MODULES, "Loading USB mass-storage drivers...",
                 UI_TONE_ACCENT, err_ptrs, err_count, NULL);
  fails += load_irx("usbd", usbd_irx, size_usbd_irx, 0, NULL) < 0;
  fails += load_irx("bdm", bdm_irx, size_bdm_irx, 0, NULL) < 0;
  fails += load_irx("bdmfs_fatfs", bdmfs_fatfs_irx, size_bdmfs_fatfs_irx, 0,
                    NULL) < 0;
  fails +=
      load_irx("usbmass_bd", usbmass_bd_irx, size_usbmass_bd_irx, 0, NULL) < 0;

  ui_boot_render(11, IOP_TOTAL_MODULES,
                 "Loading DualShock 2 controller drivers...", UI_TONE_ACCENT,
                 err_ptrs, err_count, NULL);
  fails += load_irx("sio2man", sio2man_irx, size_sio2man_irx, 0, NULL) < 0;
  fails += load_irx("padman", padman_irx, size_padman_irx, 0, NULL) < 0;

  if (fails == 0) {
    ui_boot_render(IOP_TOTAL_MODULES, IOP_TOTAL_MODULES, "System modules ready",
                   UI_TONE_OK, err_ptrs, err_count, "Hardware ready!");
  } else {
    ui_boot_render(IOP_TOTAL_MODULES, IOP_TOTAL_MODULES,
                   "System module initialization failed", UI_TONE_ERR, err_ptrs,
                   err_count,
                   "Initialization error - reset or power-cycle console");
  }
  return fails == 0 ? 0 : -1;
}
