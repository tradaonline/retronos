# Retronos TG5050 — Chuẩn bị mang Plastron lên TrimUI Smart Pro S

Tài liệu này nối tiếp mốc probe RAM-only trong [RETRONOS.md](RETRONOS.md) và [RETRONOS-OPERATIONS.vi.md](RETRONOS-OPERATIONS.vi.md), bám sát quy trình port của [docs/porting.md](docs/porting.md) và nguyên tắc **root cause, không đoán mò thông số phần cứng** trong [CONTRIBUTING.md](CONTRIBUTING.md).

## 1. Gate bắt buộc trước khi boot Plastron trên máy thật

1. **Qua gate boot SD RAM-only (có blink):**
   - Ghi `retronos-tg5050-probe-blink.img` (ưu tiên layout tham chiếu 6 GB trước, sau đó mới thử bản 2 GiB) lên thẻ microSD phụ.
   - Xác nhận trên TG5050: đèn nền nháy 3 lần rồi trả về độ sáng ban đầu, và qua UART (`115200 8N1`, 3.3V, không nối VCC) thấy marker `Retronos TG5050 probe: RAM only; no storage mounted`, `/proc/cmdline`, `/proc/mounts` không mount eMMC/SD.
   - Rút thẻ phụ, khởi động lại máy để xác nhận Stock OS trên eMMC không bị ảnh hưởng.
2. **Thu thập bằng chứng phần cứng trực tiếp từ máy thật (Stock OS hoặc UART shell):**
   - `uname -a`, `/proc/cmdline`, `/proc/partitions`, `/sys/class/block/mmcblk*/device/type` (chứng minh định danh thẻ SD động, không hardcode `mmcblk0`/`mmcblk1`).
   - `lsmod` và `modinfo` của `mali_kbase.ko`, `aic8800*.ko` (chốt `vermagic` và thứ tự nạp module).
   - `readelf -d libmali.so` + `strings libmali.so | grep '^GLIBC_'` + `nm -D libmali.so | grep -E 'gbm_|fbdev|wl_display'` (chốt phiên bản glibc tối thiểu và backend hiển thị: `gbm/drm` hay `fbdev`).
   - `evtest` từng phím + 2 cần TMR (L3/R3) + công tắc FN để chốt mã `EV_KEY`/`EV_ABS` và min/max/deadzone.
   - Đường dẫn sysfs thật của backlight, thermal zones, quạt PWM/hwmon, PMIC (AXP2202/AXP717), LED, và `aplay -l` / `amixer scontrols`.

## 2. Scaffolding Plastron Stage-1 đã chuẩn bị (`tg5050-base`)

Để không phải đoán trước profile ZyperOS hay kéo theo các blob chưa kiểm định, nhánh hiện có sẵn flavor trung gian `tg5050-base` (tương tự `base.flavor` và `qemu.flavor`):

- [plastron/buildroot/board/tg5050/tg5050-base.flavor](plastron/buildroot/board/tg5050/tg5050-base.flavor): không đặt `DEVICE=` (giữ sạch `make check-plastron-flavors` và `make check-devices`).
- [plastron/buildroot/configs/tg5050_base_defconfig](plastron/buildroot/configs/tg5050_base_defconfig): `aarch64`, `cortex-a55`, `glibc`, `BR2_KERNEL_HEADERS_5_15=y` (khớp Vendor BSP 5.15.147), rootfs `squashfs` LZ4, kèm `evtest`, `alsa-utils`, `util-linux`, `exfatprogs`, `dropbear`. Không build kernel mainline.
- [plastron/buildroot/board/tg5050/rootfs-overlay/etc/inittab](plastron/buildroot/board/tg5050/rootfs-overlay/etc/inittab) & [fstab](plastron/buildroot/board/tg5050/rootfs-overlay/etc/fstab): chỉ mount virtual fs và mở shell console UART, **không chạm eMMC**.
- [plastron/buildroot/board/tg5050/post-build.sh](plastron/buildroot/board/tg5050/post-build.sh): tạo `/boot`, `/mnt/SDCARD`, giữ chỗ mount ngoài (read-only) cho blob vendor sau khi đã audit.

### Lệnh build thử trên host (Docker/Podman)

```bash
# Kiểm tra tính hợp lệ của flavor và các check device hiện có
make check-plastron-flavors
make check-devices

# Build Stage-1 rootfs (lần đầu build toolchain mất thời gian; các lần sau nhanh với DEV=1)
make -C plastron tg5050-base DEV=1
```

Kết quả xuất ra: `plastron/out/tg5050-base-rootfs.squashfs`.

## 3. Lộ trình chuyển từ `tg5050-base` sang full Retronos (`DEVICE=tg5050`)

Chỉ thực hiện từng bước sau khi bước trước đã có bằng chứng trên phần cứng thật:

1. **Direct GPT `PARTUUID` SquashFS boot (đã chứng minh từ IKCFG kernel 5.15.147):** Kernel Vendor BSP 5.15.147 biên dịch với `# CONFIG_BLK_DEV_INITRD is not set` nhưng bật sẵn `CONFIG_EFI_PARTITION=y`, `CONFIG_SQUASHFS=y`, `CONFIG_SQUASHFS_LZ4=y`. Do đó kernel bỏ qua hoàn toàn initramfs/`rdinit=`. [tools/build-tg5050-plastron-image.py](tools/build-tg5050-plastron-image.py) giữ nguyên Android boot image gốc ở phân vùng 3, đặt `tg5050-base-rootfs.squashfs` vào phân vùng 5 (512 MiB) và truyền `root=PARTUUID=9d103d1f-c53e-412f-9f37-a4ce65a3bc00 rootfstype=squashfs ro rootwait init=/sbin/init` (tuyệt đối không hardcode `mmcblk0` để không đụng eMMC), kèm `RETROLOG.ID` trên FAT để `/usr/sbin/tg5050-bringup-audit` ghi `PLAST1.LOG` và nháy đèn nền 3 lần.
2. **External vendor blobs (read-only mount, không commit vào repo):** Tạo biến tương tự `BRICK_GPU`/`BRICK_XR829` trong `plastron/Makefile` (ví dụ `TG5050_BLOBS`) để nạp `/lib/modules/5.15.147`, `libmali.so` (+ Vulkan ICD nếu có), và firmware `aic8800` đã kiểm định ABI/vermagic.
3. **Display + Input + Thermal proof:** Trên shell `tg5050-base`, xác nhận `modprobe mali_kbase`, vẽ thử khung hình SDL2 1280×720 đúng hướng, đo `evtest`, chốt ngưỡng nhiệt/quạt dựa theo hành vi stock.
4. **Thêm thiết bị vào ZyperOS theo [docs/porting.md](docs/porting.md):**
   - `config/handhelds` → `make device-files`
   - `src/device/tg5050_build.c`, `tg5050_profile.c`, `tg5050_input.h`, backend + `diatom/port/tg5050.*`, `sd/tg5050/device.sh`
   - Đổi `tg5050-base.flavor` thành `tg5050.flavor` (`DEVICE=tg5050`, `SOC=a523`, `DEFCONFIG=tg5050_defconfig`) và chạy đầy đủ `make check-devicegen`, `make check-devices`, `make check-platform-hooks`, `make check-plastron-flavors`, `make check-inmodel`.
