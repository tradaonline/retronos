# Retronos TG5050 — Cài đặt, cập nhật và phát hành

Tài liệu vận hành cho bản Retronos trên TrimUI Smart Pro S (TG5050), áp dụng từ v1.0.9 (image gọn, phân vùng lưu trữ exFAT `p6`). Phần giới thiệu tính năng nằm ở [README.vi.md](../README.vi.md).

## 1. Cài đặt lần đầu

1. Tải `retronos-tg5050.img.xz` và `SHA256SUMS` từ [bản phát hành mới nhất](https://github.com/tradaonline/retronos/releases/latest), rồi kiểm tra:

   ```bash
   sha256sum -c SHA256SUMS --ignore-missing
   ```

2. Ghi image ra **cả thẻ** microSD (tối thiểu 2 GB, nên dùng 8 GB trở lên). Việc ghi xoá toàn bộ dữ liệu trên thẻ.
   - Windows / macOS / Linux: BalenaEtcher, Rufus hoặc Raspberry Pi Imager, chọn thẳng file `.img.xz`.
   - Linux dòng lệnh (thay `/dev/sdX` bằng đúng thẻ, kiểm tra bằng `lsblk`):

     ```bash
     xzcat retronos-tg5050.img.xz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
     ```

3. Tắt hẳn máy, lắp thẻ, bật máy. Máy khởi động từ thẻ; rút thẻ ra thì máy trở lại firmware gốc trong bộ nhớ trong.

### Lần khởi động đầu tiên

Image chỉ chiếm khoảng 800 MiB. Ở lần khởi động đầu, `tg5050-datapart` tạo phân vùng `p6` (exFAT, nhãn `RETRONOS`) trên toàn bộ phần còn lại của thẻ. Đèn LED chuyển màu cam trong lúc tạo; đừng tắt máy khi đèn còn cam. Sau đó máy vào menu và các thư mục `Roms`, `Bios`, `Saves`, `Music`... đã có sẵn trên `p6`.

Chép game vào `Roms/<hệ máy>/` bằng một trong hai cách:
- Rút thẻ, cắm vào máy tính: ổ `RETRONOS` (exFAT) đọc ghi được trên Windows, macOS và Linux, nhận file lớn hơn 4 GiB.
- Trên máy: **Cài đặt > Kết nối > Chuyển tệp Wi-Fi**, rồi mở `http://retronos.local` từ máy tính cùng mạng.

## 2. Bố cục thẻ

| Phân vùng | Dung lượng | Định dạng | Chức năng |
|---|---|---|---|
| `p1` | 128 MiB | FAT32 (`TG5050BOOT`) | `RETROLOG.ID`, `bootlogo.bmp`; gắn chỉ đọc tại `/boot` |
| `p2` | 16 MiB | Raw | Biến môi trường U-Boot |
| `p3` | 96 MiB | Android boot.img | Kernel gốc 5.15.147 của TrimUI |
| `p4` | 8 MiB | ext4 | `init` giai đoạn 1: đặt độ sáng sớm, ghi bản OTA đã chờ sẵn vào `p5` |
| `p5` | 512 MiB | SquashFS | Hệ thống Retronos (chỉ đọc) |
| `p6` | phần còn lại | exFAT (`RETRONOS`) | Game, BIOS, save, nhạc, `.userdata/` (cấu hình), `.dev/` (bản OTA chờ cài); gắn tại `/mnt/SDCARD` |

Hệ thống chiếm khoảng 0,7 GB trên thẻ; phần còn lại là của bạn.

### Thẻ đã ghi bằng v1.0.8 trở về trước

Thẻ cũ có `p1` FAT32 5 GiB chứa cả dữ liệu. Sau khi cập nhật lên v1.0.9 trở lên:
- Nếu phần trống sau `p5` chứa đủ toàn bộ dữ liệu đang có trên `p1` (cộng 64 MiB dự phòng), máy tạo `p6` và chuyển dữ liệu sang. Đèn cam sáng trong lúc chuyển (khoảng 3 phút cho 2,8 GB). Dữ liệu chỉ bị xoá khỏi `p1` sau khi mọi file đã chép xong.
- Nếu không đủ chỗ, `p1` vẫn là nơi lưu dữ liệu và không có gì mất.
- Phân vùng `p1` 5 GiB cũ vẫn nằm lại trên thẻ. Muốn lấy lại chỗ đó thì sao lưu dữ liệu, ghi lại thẻ bằng image mới, rồi chép dữ liệu về.

### Sao lưu và khôi phục

Mọi thứ của người dùng nằm trên `p6`. Sao lưu bằng cách chép toàn bộ ổ `RETRONOS` (kể cả thư mục ẩn `.userdata`) sang máy tính. Tài khoản RetroAchievements, cài đặt và thư viện nằm trong `.userdata/`; save nằm trong `Saves/`.

## 3. Cập nhật OTA

### Trên máy

- Vào **MENU > Cập nhật hệ thống**. Máy tải bản mới, kiểm tra SHA-256, đặt vào `.dev/` trên `p6`, rồi yêu cầu khởi động lại.
- Ở lần khởi động kế tiếp, `p4` ghi bản mới vào `p5` (đèn cam, khoảng 10 giây), nên lần khởi động đó mất khoảng 15 giây thay vì khoảng 5 giây.
- Máy từ chối tải khi pin dưới 25% mà không cắm sạc.

### Máy tự kiểm tra khi nào

- Chỉ khi có Wi-Fi. Không có mạng thì không kiểm tra.
- Mỗi lần vừa kết nối Wi-Fi, trừ khi đã kiểm tra trong 5 phút gần nhất.
- Mỗi 24 giờ khi Wi-Fi bật liên tục.
- Bắt đầu từ 30 giây sau khi khởi động, kể cả khi đang chơi game.
- Có bản mới thì báo một lần cho mỗi phiên bản: trên menu, hoặc bằng thông báo nổi khi đang chơi. Máy không tự tải; nó chỉ tự tiếp tục một lượt tải bị ngắt giữa chừng.

### Nguồn cập nhật

- Kênh ổn định: `https://github.com/tradaonline/retronos/releases/latest/download/retronos-tg5050-update.txt`
- Kênh thử nghiệm: cùng địa chỉ với tên `retronos-tg5050-test-update.txt`.
- Nguồn riêng (ví dụ máy chủ trong mạng LAN): ghi URL vào dòng đầu của `.userdata/tg5050/update/source`.

File `retronos-tg5050-update.txt` nêu phiên bản, kích thước và SHA-256 của `tg5050-ui-rootfs.squashfs` (`p5`) và `tg5050-p4.ext4` (`p4`). Bản OTA chỉ thay `p4` và `p5`; kernel (`p3`), U-Boot env (`p2`) và dữ liệu trên `p6` không bị động tới.

### Khi cập nhật hỏng

- Với bootstrap có kiểm tra đọc lại, `p4` kiểm tra kích thước và SHA-256 theo metadata trước khi ghi `p3`/`p5`, rồi đối chiếu SHA-256 toàn bộ vùng vừa ghi. Nếu đọc lại không khớp, giữ bản chờ để thử lại. Không có A/B hoặc tự khôi phục bản trước: mất điện trong lúc ghi `p3` hoặc `p4` vẫn có thể phải phục hồi thẻ từ máy tính. Thử bản mới trên thẻ phụ trước khi dùng trên thẻ chính.
- Sau khi ghi, `p4` viết kết quả vào `BOOTP4.LOG` ở gốc `p6` (`UPDATE_STATUS=applied_<số byte>` là thành công).
- Nếu máy không vào được menu: đèn nền nháy hai lần nghĩa là `p4` không gắn được `p5`; lý do nằm trong `BOOTP4.LOG` trên `p1`. Cách sửa chắc chắn nhất là sao lưu `p6` bằng máy tính rồi ghi lại thẻ bằng image đầy đủ.
- Rút thẻ ra thì máy luôn khởi động lại được bằng firmware gốc.

## 4. SSH và chế độ nhà phát triển

Có hai loại image:

- **Bản phát hành** (`make -C plastron tg5050-release`): không bật SSH lúc khởi động và không kèm khoá nào. Muốn dùng SSH thì bật **Cài đặt > Kết nối > Chế độ nhà phát triển**, và đặt khoá công khai của bạn vào `.userdata/tg5050/ssh/authorized_keys` trên thẻ. SSH khi đó chỉ nhận khoá, không nhận mật khẩu. Khoá nằm trên `p6` nên OTA không xoá.
- **Bản phát triển** (`make -C plastron tg5050-ui`): dropbear bật cùng Wi-Fi ở cổng 22 và cho `root` đăng nhập **không cần mật khẩu** (`dropbear -B`). Chỉ dùng trong mạng nhà, không phát hành công khai. Tắt bằng Chế độ nhà phát triển > Tắt (ghi `0` vào `.userdata/tg5050/developer`).

Các bản công khai v1.0.10 trở về trước là bản phát triển. Nếu đang dùng các bản đó ở mạng không tin cậy, hãy tắt Chế độ nhà phát triển hoặc cập nhật lên bản mới hơn.

- Khoá định danh của máy lưu tại `.userdata/tg5050/ssh/` trên thẻ, nên không đổi qua các lần khởi động lại và OTA.
- Địa chỉ: `retronos.local` (mDNS) hoặc IP hiện trong Cài đặt > Kết nối.
- Log: `/tmp/UI.LOG` (launcher và Diatom), `dmesg`, `.userdata/tg5050/logs/wifi.log`.
- Wi-Fi của máy có tiết kiệm điện; nếu SSH không phản hồi, ping máy trước rồi thử lại.

## 5. Build

Cần Docker. Blob và image gốc của TrimUI nằm ngoài repo, ở `../retrox`.

```bash
make -C plastron tg5050-ui            # rootfs: plastron/out/tg5050-ui-rootfs.squashfs (khoảng 3 phút)
make -C plastron tg5050-ui CLEAN=1    # build sạch từ đầu (khoảng 1 giờ)
TG5050_LAN_DIR=/nonexistent make -C plastron tg5050-image   # đóng gói bản phát triển để thử
make -C plastron tg5050-release       # bản phát hành công khai, một bước: rootfs không SSH + image + manifest
```

`tg5050-image` đóng gói vào `plastron/out/`: `retronos-tg5050.img.xz`, `tg5050-ui-rootfs.squashfs`, `tg5050-p4.ext4`, hai file manifest OTA và `SHA256SUMS`. Nó dùng `retronos-tg5050.img.xz` của lần build trước làm nền, và giữ `tg5050-p4.ext4` nguyên từng byte khi `p4-init` không đổi. Đặt `TG5050_LAN_DIR=/nonexistent` để không chép bản build sang máy chủ file trong LAN.

Kiểm tra trên máy tính: `make check-tg5050-datapart` (logic tạo và chuyển `p6`) và `make check-tg5050-update` (tải OTA, kiểm tra dữ liệu ghi và dự phòng quạt).

### Đẩy thẳng lên máy qua Wi-Fi

```bash
sh tools/tg5050-wifi-push.sh <IP hoặc retronos.local> plastron/out/tg5050-ui-rootfs.squashfs
TG5050_P4=plastron/out/tg5050-p4.ext4 sh tools/tg5050-wifi-push.sh <IP> plastron/out/tg5050-ui-rootfs.squashfs
```

Script chép rootfs vào `.dev/` trên máy, kiểm tra SHA-256, rồi khởi động lại để `p4` ghi vào `p5`. Với `TG5050_P4`, nó ghi thẳng `p4` nếu khác bản trên máy.

## 6. Phát hành

1. Tăng số trong `config/tg5050-version`.
2. Viết `docs/releases/v<phiên bản>-tg5050.md`.
3. Chạy `make -C plastron tg5050-release` (build từ thư mục trống, lâu hơn build thường), rồi kiểm tra `sha256sum -c SHA256SUMS` trong `plastron/out/`.
4. Đẩy lên một máy thật bằng `tg5050-wifi-push.sh` và kiểm tra: vào được menu, `BOOTP4.LOG` báo `applied`, chạy thử một game, Wi-Fi và SSH hoạt động.
5. Đẩy code: `git push origin retronos:main`.
6. Tạo bản phát hành, kèm đủ 6 file trong `plastron/out/`:

   ```bash
   cd plastron/out
   gh release create v<phiên bản>-tg5050 -R tradaonline/retronos --target main --latest \
     --title "Retronos v<phiên bản> (TG5050)" --notes-file ../../docs/releases/v<phiên bản>-tg5050.md \
     retronos-tg5050.img.xz tg5050-ui-rootfs.squashfs tg5050-p4.ext4 \
     retronos-tg5050-update.txt retronos-tg5050-test-update.txt SHA256SUMS
   ```

7. Xác nhận đường OTA công khai trả về đúng phiên bản:

   ```bash
   curl -sL https://github.com/tradaonline/retronos/releases/latest/download/retronos-tg5050-update.txt | head -5
   ```

Ngay khi bản phát hành được đánh dấu "latest", mọi máy có Wi-Fi sẽ thấy bản mới trong vòng 24 giờ. Không ghi đè file của một phiên bản đã phát hành; sửa lỗi thì ra phiên bản mới.

## 7. Kernel

Retronos dùng kernel nhị phân gốc của TrimUI (5.15.147) trong `p3`. Kernel mở chưa dùng được cho máy này (kết luận ngày 2026-12-10): nguồn BSP công khai không khớp driver màn hình của TrimUI, và Linux chính thức chưa hỗ trợ hiển thị cho A523. `make -C plastron tg5050-kernel` và `TG5050_USE_OPEN_KERNEL=1` chỉ để thử nghiệm; thử lại cần cáp UART để đọc log khởi động.
