<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="res/web/retronos-mark.svg">
    <img src="res/web/retronos-mark-light.svg" width="260" alt="Retronos">
  </picture>
</p>

# Retronos — TrimUI Smart Pro S (TG5050) (Tiếng Việt)

> [Read in English (README.md)](README.md)

**Retronos** là bản hệ điều hành mã nguồn mở tùy biến dựa trên [ZyperOS](https://github.com/tarikbc/ZyperOS) (tác giả gốc Tarik Caramanico), được port và tối ưu riêng cho **TrimUI Smart Pro S (`TG5050`)**. Toàn bộ hệ điều hành chạy độc lập trên thẻ nhớ microSD, **không đụng chạm phân vùng eMMC gốc** (tháo thẻ nhớ là máy khởi động lại vào ROM gốc bình thường).

---

## Các dòng máy Retronos khác

Bạn đang tìm Retronos cho dòng máy cầm tay khác? Tất cả các bản port đều dùng chung launcher, RomM tích hợp (đồng bộ save và điểm chơi tiếp giữa các máy), và giao diện 9 ngôn ngữ:

- **Anbernic RG SP (`H700`)** — [tradaonline/retronos-rgsp](https://github.com/tradaonline/retronos-rgsp): máy gập màn 720×480, hỗ trợ loa/tay cầm Bluetooth song song, xuất HDMI 720p60, USB Flash Drive và cập nhật OTA qua Wi-Fi.
- **Anbernic RG353V (`RK3566`)** — [tradaonline/retronos-rg353v](https://github.com/tradaonline/retronos-rg353v): máy dọc màn 640×480 cảm ứng, GPU Mali-G52 Panfrost, hỗ trợ 2 khe thẻ nhớ (`TF1`+`TF2`), Mini-HDMI và cập nhật A/B OTA qua Wi-Fi.

## RomM có sẵn trong launcher

Retronos có **client [RomM](https://github.com/rommapp/romm) nằm ngay trong launcher**: hai hàng ở cuối **MENU › Games › Downloads**. Không phải cài thêm, không phải dùng một app riêng với giao diện và cách bấm khác. Ở các firmware khác cho máy cầm tay, RomM là một app cài thêm riêng; ROM gốc của TG5050 thì không có.

- **Ghép nối một lần, không gõ mật khẩu:** nhập địa chỉ server, rồi duyệt mã 8 ký tự (hoặc quét QR) trên trang thiết bị của RomM bằng điện thoại.
- **Cả thư viện trên máy:** các hệ máy kèm số game đã có trên thẻ, danh sách game của từng hệ kèm ảnh bìa game đang chọn, và tìm trên mọi hệ máy, kết quả hiện ngay khi gõ. Danh mục được lưu trên thẻ, nên mở được cả khi offline.
- **Bấm một nút là tải:** A đưa game vào hàng đợi; game vào đúng thư mục `Roms/` (kèm BIOS) và hiện ngay trên shelf. Tải một tệp một lúc cho game mượt và máy mát; tải dở thì tải tiếp, mất Wi-Fi thì tự chạy lại khi có mạng.
- **Đồng bộ save:** lấy save mới nhất trước khi chơi, gửi lên khi thoát, giữ 5 bản sao lưu mỗi game trong `Saves/.romm-backup`. Chỉ hỏi khi cả hai bên cùng đổi. Server chậm hay không trả lời cũng không bao giờ chặn game.
- **Điểm chơi tiếp giữa các máy:** save state tự động của mỗi game RomM được gửi lên sau khi chơi và tải về máy Retronos kia trước khi game chạy, nên chơi tiếp đúng chỗ đã dừng. Thiết kế nhẹ: không chạy gì trong lúc chơi hay theo hẹn giờ, mỗi lần một tệp và chỉ sau save, mất Wi-Fi thì xếp hàng rồi gửi khi có mạng. Nếu cả hai máy cùng chơi, state mới hơn được giữ, bản bị thay được cất trong `.romm-backup`. State chỉ đi giữa các máy Retronos: trình chơi trên web của RomM dùng bản core khác nên không bao giờ hiện chúng.
- **Báo lỗi rõ ràng:** Wi-Fi, DNS, hết thời gian chờ, chứng chỉ, lỗi server, hay ghép nối đã bị gỡ trên web.
- **Đồng bộ theo ý bạn:** mọi lựa chọn của Save Sync đổi được ngay trên trang: trước khi chơi (hỏi RomM hay không), sau khi chơi (gửi hay không), khi cả hai bên cùng đổi (hỏi, giữ bản này, dùng bản RomM), số bản sao lưu (1, 3, 5 hoặc 10), bật tắt điểm chơi tiếp, và được đồng bộ gì khi dùng dữ liệu di động của điện thoại.
- **RetroAchievements từ tài khoản RomM:** thư viện hiện tiến độ thành tựu của mỗi game theo RomM ("8/43 thành tựu"), không tốn thêm request. Đăng nhập RetroAchievements tự điền tên mà tài khoản RomM đã liên kết, và sau mỗi lần mở khoá RomM được nhắc cập nhật lại tiến độ một lần. (Máy đã ghép nối trước v1.0.13 cần ghép nối lại một lần.)
- **Giờ đúng để đồng bộ:** đồng hồ được chỉnh theo mạng mỗi lần kết nối Wi-Fi, xong là dừng, không chạy nền.
- Bố cục cho màn 16:9, 4:3 và 3:2, đủ 9 ngôn ngữ. Đã thử với RomM 5.5.2.

## Tính năng quan trọng & Cải tiến nổi bật

- **Khởi động cực nhanh (~5–6 giây)** với splash **Retronos**: tắt `slub_debug=UFPZ` & `earlycon` (`loglevel=1 quiet`) trong U-Boot `p2`, strip gọn `mali_kbase.ko`, sắp xếp khối SquashFS (`squashfs-sort`), ép xung `performance` + `rcu_expedited=1` trong lúc boot, và hoãn nạp Wi-Fi/Bluetooth/SSH sang ngay sau khung hình UI đầu tiên qua FIFO `/tmp/zyperos_ready`.
- **Tối ưu RAM & Pin tối đa cho game**:
  - Loại bỏ dịch vụ chạy nền không cần thiết; daemon phần cứng `tg5050-fand` viết bằng **C thuần (< 300 KiB RAM, 0 fork ở trạng thái nghỉ)**.
  - **Lazy-load Wi-Fi/Bluetooth (`aic8800_*`)**: chỉ nạp driver khi bật mạng; tự động ngắt Wi-Fi & gỡ module sau 10 phút rảnh (khi không có SSH) để tiết kiệm pin.
  - Tinh chỉnh VM page cache (`vfs_cache_pressure=50`, `swappiness=20`, `dirty_writeback_centisecs=1500`).
- **Quick Controls Overlay (`HOME`) — mở mọi lúc kể cả đang chơi game**:
  - 6 ô điều khiển nhanh: **Hiệu năng**, **Quạt tản nhiệt**, **Wi-Fi**, **Bluetooth**, **Đèn cần gạt**, **Rung phản hồi**.
  - Bấm nhanh `A` trên **Wi-Fi / Bluetooth** để bật/tắt bất đồng bộ (không khựng UI); **giữ `A` (~0.65s)** để nhảy thẳng vào màn hình quét mạng / ghép đôi thiết bị.
- **3 chế độ Hiệu năng thực tế + Smart Balanced + đồng bộ với công tắc vật lý `FN`**:
  - **Êm ái (`quiet`)**: CPU `schedutil` giới hạn trần `1.032 / 1.200 GHz`, GPU `simple_ondemand` trần `400 MHz`.
  - **Cân bằng (`balanced`)**: tự động nâng xung khi chạy hệ máy nặng 3D (PS1, PSP, Dreamcast, N64, Saturn, NAOMI, Atomiswave, 3DO, NDS) và giữ mát/tiết kiệm pin cho các hệ máy nhẹ 2D.
  - **Hiệu năng cao (`performance` / gạt `FN`)**: CPU `performance` khóa tối đa `1.416 / 2.160 GHz`, GPU `performance` khóa `888 MHz`. Khi gạt `FN` ở chế độ Hiệu năng cao, xung chỉ khóa tối đa lúc đang chơi game; ở màn hình chính và menu máy về mức Quiet để không nóng và quạt không quay liên tục.
- **PSP chạy Vulkan như ROM gốc**: PPSSPP mặc định vẽ bằng Vulkan của Mali-G57 (vẫn chọn OpenGL ES được trong Core Settings của từng game), và được build riêng cho Cortex-A55. Ở một cảnh nặng của God of War: Ghost of Sparta, Vulkan chạy 0.93x tốc độ thật, OpenGL ES chỉ 0.61x. Vulkan chỉ được nạp khi mở game PSP, và trình giả lập trả lại RAM khi thoát game.
- **Hỗ trợ đa ngôn ngữ**: hỗ trợ nhiều ngôn ngữ giao diện ngay trong **MENU → Ngôn ngữ** với font Lexend hiển thị đầy đủ dấu.
- **Hệ sinh thái game & giải trí hoàn chỉnh**:
  - 35+ core giả lập với autosave/resume, 6 slot lưu, shader CRT/LCD/Sharp-Shimmerless, RetroAchievements.
  - Trình phát nhạc/video **MP3 / MP4 (`mp4d`)** dùng ALSA `dmix` 48 kHz chia sẻ âm thanh mượt mà với tiếng bấm UI.
  - **Web File Transfer** truyền ROM/BIOS/nhạc qua trình duyệt có mã PIN bảo vệ, và **cập nhật OTA qua Wi-Fi** không cần tháo thẻ.

---

## Ưu điểm so với ROM gốc (Stock Firmware)

| Hạng mục | ROM gốc (Stock) | Retronos (TG5050) |
|---|---|---|
| **Cài đặt & an toàn eMMC** | Cài trên eMMC nội bộ | Chạy 100% từ microSD, không động eMMC |
| **Thời gian khởi động** | ~25–35 giây | **~5–6 giây**, boot splash Retronos đồng nhất |
| **RAM trống khả dụng** | ~650 MB | **~740 MB / 960 MB** (MemAvailable ở màn hình chính sau khi boot, bật Wi‑Fi) |
| **Giao diện & trải nghiệm** | Cơ bản, ít tùy biến | UI 60fps hiện đại (Light/Dark, 10 màu nhấn, box art + video preview, Quick Controls `HOME`) |
| **Quản lý RAM & Pin** | Nhiều tiến trình nền | Daemon C < 300 KiB RAM, lazy-load & auto-idle `aic8800` |
| **Kiểm soát Hiệu năng & Quạt** | Hạn chế | 3 mức xung CPU/GPU thật + 6 mức quạt PWM (`Tự động` / `0..4`) + `FN` |
| **Chép game & Cập nhật OS** | Tháo thẻ nhớ | Web File Transfer + **OTA Wi-Fi** trực tiếp vào phân vùng `p5`, kiểm tra SHA-256 trước và sau khi ghi, có nút Hủy |
| **RomM** | Không có | **Có sẵn trong launcher:** duyệt, tải game, đồng bộ save, điểm chơi tiếp giữa các máy, tiến độ RetroAchievements |
| **Đồ họa PSP** | Vulkan hoặc OpenGL ES | **Mặc định Vulkan**, chọn OpenGL ES theo từng game |

---

## Cài đặt lần đầu lên thẻ microSD

File image: `plastron/out/retronos-tg5050.img.xz` (kiểm tra SHA-256 trong `plastron/out/SHA256SUMS`).

- **Windows / macOS / Linux**: dùng **BalenaEtcher**, **Rufus**, hoặc **Raspberry Pi Imager** — chọn file `.img.xz` và ghi ra thẻ (tối thiểu 8 GB).
- **Linux CLI**:
  ```bash
  xzcat plastron/out/retronos-tg5050.img.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
  ```

### Bố cục phân vùng GPT của thẻ nhớ
Image chỉ khoảng 800 MiB. Lần khởi động đầu, phần còn lại của thẻ được tạo thành phân vùng exFAT `RETRONOS` (`p6`, đèn LED màu cam trong lúc tạo).

| Phân vùng | Dung lượng | Định dạng | Chức năng |
|---|---|---|---|
| `p1` | 128 MiB | FAT32 (`TG5050BOOT`) | `RETROLOG.ID`, `bootlogo.bmp` (chỉ đọc tại `/boot`) |
| `p2` | 16 MiB | Raw | Biến môi trường U-Boot |
| `p3` | 96 MiB | Android boot.img | Linux Kernel 5.15.147 + DTB |
| `p4` | 8 MiB | ext4 | `init` giai đoạn 1 (khôi phục độ sáng sớm + tự động nạp OTA vào `p5`) |
| `p5` | 512 MiB | SquashFS (LZ4) | Rootfs Retronos (`tg5050-ui-rootfs.squashfs`) |
| `p6` | phần còn lại | exFAT (`RETRONOS`) | ROMs, BIOS, Saves, Music, `.userdata/`, `.dev/` (chỗ chứa bản OTA), mount tại `/mnt/SDCARD` |

Thẻ đã ghi bằng v1.0.8 trở về trước (`p1` FAT32 5 GiB) vẫn dùng được: sau khi OTA, `p6` chỉ được tạo khi phần trống sau `p5` chứa đủ toàn bộ dữ liệu trên `p1`, rồi dữ liệu được chuyển sang `p6`; nếu không đủ chỗ thì `p1` vẫn là nơi lưu dữ liệu.

---

## Build & Cập nhật OTA

```bash
make -C plastron tg5050-ui       # out/tg5050-ui-rootfs.squashfs
make -C plastron tg5050-image    # đóng gói retronos-tg5050.img.xz + retronos-tg5050-update.txt + SHA256SUMS
```

- **OTA qua Wi-Fi trực tiếp trên máy**: bật Wi-Fi → **MENU → Cập nhật hệ thống** (mặc định kiểm tra manifest từ GitHub Releases `tradaonline/retronos`; hoặc trỏ sang URL riêng qua `.userdata/tg5050/update/source`).
- **Đẩy nhanh qua Wi-Fi từ PC**: `make -C plastron tg5050-ota HOST=retronos.local`.

Hướng dẫn vận hành đầy đủ (cài đặt, bố cục thẻ, OTA, SSH, phát hành): [docs/operations-tg5050.vi.md](docs/operations-tg5050.vi.md).

---

## Chơi game Nintendo 3DS với Pocket Native (Tùy chọn)

Retronos không đóng gói sẵn ứng dụng giả lập hay khóa giải mã 3DS, nhưng đã tích hợp sẵn **icon máy Nintendo 3DS** trên màn hình Home cho **[Pocket Native](https://github.com/whovian64/pocket-native)** (trình biên dịch tĩnh chuyển mã game 3DS sang ARM64 chạy native cực mượt). Khi bạn cài Pocket Native lên thẻ nhớ, hệ máy **Nintendo 3DS** sẽ tự hiện ở Home, bấm **A** mở thẳng ứng dụng, hiển thị số game đã build và tự ẩn mục `Pocket Native` trùng trong kệ **Ports**.

### 1. Cài đặt Pocket Native lên thẻ nhớ

1. Tải bản `pocket-native-handheld-*-aarch64.zip` mới nhất tại **[whovian64/pocket-native Releases](https://github.com/whovian64/pocket-native/releases)**.
2. Giải nén file `Pocket Native.sh` và thư mục `Pocket Native/` vào đúng thư mục `Roms/Ports/` trên phân vùng `RETRONOS` (qua Web File Transfer hoặc cắm đầu đọc thẻ):
   ```text
   RETRONOS/
   └── Roms/
       ├── Ports/
       │   ├── Pocket Native.sh
       │   └── Pocket Native/
       │       └── engine/...
       └── 3ds/
           ├── <ten-game>.3ds / .cia / .cci
           └── aes_keys.txt          (chỉ cần nếu dùng ROM mã hóa)
   ```
3. Khởi động lại máy (hoặc **Quét lại thư viện**): icon **Nintendo 3DS** sẽ tự động xuất hiện trên màn hình chính.

### 2. Cài và build ROM 3DS

1. Chép các file ROM `.3ds`, `.cia` hoặc `.cci` (kèm file Update/DLC `.cia` nếu có) vào thư mục `Roms/3ds/`.
   - **ROM đã giải mã (Decrypted):** dùng được ngay, không cần file khóa.
   - **ROM còn mã hóa (Encrypted — gồm đa số bản Update/DLC `.cia`):** chép file khóa `aes_keys.txt` của bạn vào `Roms/3ds/aes_keys.txt`.
2. Từ màn hình chính, chọn icon **Nintendo 3DS** để mở thẳng Pocket Native.
3. Lần đầu mở, vào **Settings → ROM folder** và trỏ tới `/mnt/SDCARD/Roms/3ds`.
4. Chọn **Add games**, bấm **A** chọn game (hoặc **X** chọn tất cả) rồi bấm **START** để máy tự biên dịch sang mã native.
5. **Gợi ý hiển thị đẹp trên TrimUI Smart Pro S (16:9):** vào **Settings → Display** (hoặc bấm `L3 + R2` trong game), đặt **Layout** là **Top only** (khi cần xem màn dưới bấm **L2** để đảo nhanh) hoặc **Overlay**, và bật **Widescreen = Auto** cho game 3D.

---

## Giấy phép (License)
Retronos được phát hành theo [GNU General Public License v3.0](LICENSE) kèm [NOTICE](NOTICE) và [TRADEMARK.md](TRADEMARK.md), phát triển dựa trên mã nguồn mở ZyperOS của Tarik Caramanico.
