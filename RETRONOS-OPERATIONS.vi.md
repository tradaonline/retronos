# Retronos TG5050 — Cài đặt, server OTA và phát hành

## 1. Phạm vi hiện tại

- **Cài được để thử:** hai image chẩn đoán BusyBox, chạy trong RAM. Bản giữ layout tham chiếu (~6 GB) là lựa chọn thử đầu tiên; bản 2 GiB thay đổi vị trí các phân vùng GPT, chưa nghiệm thu boot. Cả hai không có launcher, Wi‑Fi hay OTA.
- **Đã thử trên Linux:** updater gốc phát hiện và tải gói ký qua LAN, từ chối khóa lạ, áp dụng trên thư mục giả lập và quay lui sau hai lần khởi động mô phỏng không xác nhận. Đây không phải nghiệm thu TG5050.
- **Chưa phát hành:** image Retronos đầy đủ và OTA trên máy thật. Không dùng gói mẫu trên firmware stock. Xem [ghi chú boot](RETRONOS.md) và [bằng chứng LAN](RETRONOS-LAN.md).

## 2. Ghi thẻ và thử boot

1. Dùng **thẻ microSD phụ**, khuyến nghị 16 GB trở lên, đầu đọc tốt. Sao lưu trước: ghi ảnh đĩa **xóa dữ liệu trên thẻ đích**. Không sử dụng thẻ có game/save đang dùng. Trên Linux `192.168.88.99`, ảnh có sẵn trong `/home/jack/dev/hardware/trimuismartpros/retrox/reference/`.
2. Chọn **một** image. Không ghi lại nếu lần ghi ảnh tham chiếu đang chạy. Kiểm tra SHA-256 trước khi ghi:

   ```bash
   cd /home/jack/dev/hardware/trimuismartpros/retrox/reference
   sha256sum retronos-tg5050-probe-blink.img retronos-tg5050-probe-blink-2g.img
   ```

   - `retronos-tg5050-probe-blink.img` (layout tham chiếu ~6 GB, có nháy backlight 3 lần): `8a32775b74491312312d7e7952deea3abfccb36b35d79e3065650b2635c50b5a`
   - `retronos-tg5050-probe-blink-2g.img` (bản 2 GiB, có nháy backlight 3 lần): `01c7539411178e9652c7dc8b5ed91e5764d81ea15b4497adaf7530f07228b4b9`
   - Bản probe cũ không nháy: `retronos-tg5050-probe.img` (`5c5b0fa219cda3985bc4f34bd1a8af999b3773645821d6f19747d4b6434f7ecf`), `retronos-tg5050-probe-2g.img` (`f791ddd50641adbb6abb198b60901fa6eb141973d51c28f7c72b52899083afe2`)

3. Dùng trình ghi ảnh đĩa có bước xác minh (ví dụ balenaEtcher): chọn file `.img`, chọn **đúng cả thẻ**, không chọn một phân vùng, xác nhận dung lượng và đầu đọc, rồi ghi. Trên Linux đối chiếu bằng `lsblk -b -o NAME,PATH,TYPE,SIZE,RM,RO,TRAN,MODEL,MOUNTPOINTS`. Không mặc định `/dev/sda` hay `/dev/sdb` vì tên có thể đổi. Không cần format trước và không kéo thả `.img` vào phân vùng FAT. Chờ bước xác minh hoàn tất, unmount/eject thẻ trước khi tháo. Nếu báo lỗi I/O hoặc checksum sai, **không boot thẻ**; kiểm tra lại đầu đọc/cổng/thẻ.
4. Tắt hẳn TrimUI, lắp thẻ phụ, rồi bật và thu log UART trên console BSP (`115200 8N1`). Dùng adapter UART logic 3,3 V, chỉ nối GND và TX/RX chéo sau khi xác minh pinout, **không nối VCC**. Kết quả cần thấy: marker `Retronos TG5050 probe: RAM only; no storage mounted`, `/proc/cmdline` đúng probe, và `/proc/mounts` không có mount từ SD/eMMC. Màn hình đen hoặc logo đứng không đủ để kết luận; dùng log serial. Không chạy recovery stock hay lệnh ghi lưu trữ trong bài test.
5. Tắt máy, rút thẻ phụ, boot lại stock. Giữ log UART và kết quả so với stock. Nếu chưa chứng minh boot từ SD, chưa thử rootfs ghi được hay OTA. Kiểm tra trên host không chứng minh Vendor U-Boot không ghi eMMC.

## 3. Setup server OTA lab trên LAN

Không cần server mới trên máy hiện tại. `filesrv.service` phục vụ thư mục `/home/jack/dev/bun/filesrv/files/` tại `http://192.168.88.99:8118/files/`. Chỉ dùng GET/HEAD; upload qua SSH/SCP hoặc chép nội bộ, không cần API upload. Máy client phải truy cập được IP/port qua LAN, không mở port Internet. Kiểm tra từ một máy khác trong LAN:

```bash
curl --noproxy '*' -fSI http://192.168.88.99:8118/files/ZyperOS-tg5050-update.txt
curl --noproxy '*' -fsS -D - -o /dev/null -r 0-7 \
  http://192.168.88.99:8118/files/ZyperOS-v0.1.1-tg5050-update.zpk
```

Lệnh thứ hai phải trả **HTTP 206** và `Content-Range` đúng. Khi dựng server thay thế, dùng server file tĩnh có hỗ trợ byte ranges; kiểm tra bằng gói thật, không chỉ xem trang listing. Hai tên trên là **gói fixture lab**, không phải bản Retronos để cài. HTTP chỉ dùng lab; bản phát hành cần HTTPS, feed và khóa riêng của Retronos.

### Khóa ký và cấu hình client

- Trên máy ký đáng tin, dùng OpenSSL 3+, Python 3 và `shasum` tương thích `-a 256`. Tạo khóa Ed25519 **một lần mỗi môi trường**; không dùng lại khóa lab cho release. Từ repo:

  ```bash
  umask 077
  export ZYPEROS_UPDATE_KEYS="$HOME/.config/retronos/ota-lab/public"
  KEY="$HOME/.config/retronos/ota-lab/signing.pem"
  sh tools/update-key.sh new "$KEY"
  ```

- Giữ `signing.pem` quyền `0600`, sao lưu an toàn, không đặt trong repo hoặc webroot. Image lab phải mang **đúng public key tương ứng**, không mang private key hoặc trust root upstream. Khóa tạo mới ở ví dụ trên **không xác minh được fixture đang phục vụ**: dùng khóa public fixture tương ứng để thử fixture, hoặc ký gói mới bằng khóa lab do bạn quản lý cho client đã provision đúng khóa.
- **Sau khi có image Retronos hỗ trợ OTA:** tích hợp metadata `version`, `update 1`, `device tg5050`, public key và hook apply/rollback vào bản build. Updater upstream đọc metadata tại `/etc/zyperos/system`, public keys tại `/etc/zyperos/update-keys`. Cấu hình URL lab trên volume SD trong `.userdata/tg5050/update/source` (dòng đầu là URL đầy đủ ở trên, có `/` cuối). Cấu hình này **không biến probe hay stock thành hệ hỗ trợ OTA**. Không bật fallback sang feed ZyperOS; cần kiểm tra đường gọi update tự động và thủ công trước khi ship.

## 4. Mỗi lần đẩy bản mới lên server

**Chỉ áp dụng cho userspace.** Không đẩy kernel/BSP, bootloader hoặc layout qua quy trình này. Bước đóng gói dưới đây dùng công cụ đã chạy trên host; chỉ phát hành firmware thật sau khi build/TG5050 đã qua gate.

1. Build payload thư mục `ZyperOS/` cho **đúng TG5050** (tên nội bộ upstream hiện giữ nguyên); phải là payload đầy đủ của bản mới, không chỉ vài file thay đổi. Không trộn ROM/save/dữ liệu thật/khóa bí mật vào payload. Xác nhận `VERSION` trùng version công bố, version mới lớn hơn bản đã cài và `MIN_SYSTEM` đúng với hệ tối thiểu đã kiểm tra. Không ghi đè/reuse một version đã phát hành.
2. Trên máy ký, đặt `PAYLOAD`, `VERSION`, `MIN_SYSTEM`, `KEY`, `ZYPEROS_UPDATE_KEYS` theo môi trường đích. Tạo thư mục staging mới ngoài webroot. Chạy từ repo:

   ```bash
   OUT=$(mktemp -d)
   python3 tools/update-pack.py --kind folder --payload "$PAYLOAD" \
     --version "$VERSION" --device tg5050 --min-system "$MIN_SYSTEM" --out "$OUT"
   MANIFEST=ZyperOS-tg5050-update.txt
   PACK="ZyperOS-v${VERSION}-tg5050-update.zpk"
   sh tools/update-key.sh sign "$OUT/$MANIFEST.unsigned" "$OUT/$MANIFEST" "$KEY"
   (cd "$OUT" && sha256sum "$PACK" "$MANIFEST")
   ```

3. Trên server, chuyển **chỉ** pack `.zpk` và manifest đã ký vào vùng staging không public. Đối chiếu SHA-256 với máy ký. Xuất bản **pack trước**, giữ nguyên tên version và không ghi đè; đưa file hoàn chỉnh vào webroot bằng rename hoặc hard link từ file staging cùng filesystem (thao tác không được lộ file chép dở). Kiểm tra GET toàn bộ pack từ máy khác, đối chiếu SHA-256, kiểm tra HTTP Range trả `206`. Nếu lỗi, **không đổi manifest**.
4. Lưu một bản manifest cũ ngoài webroot; cập nhật **manifest sau cùng bằng atomic rename** của file staging hoàn chỉnh cùng filesystem, không chép đè trực tiếp. Đọc lại URL manifest và đối chiếu byte/SHA-256 với bản đã ký; kiểm tra `device tg5050`, version và tên pack khớp. Giữ pack cũ để các lượt tải đang dở không hỏng. Không publish `.unsigned`, private key hay staging logs.
5. Cập nhật **một máy thử trước**. Khi bản Retronos có OTA đã boot bình thường và Wi‑Fi hoạt động, mở `System Update`, kiểm tra đúng version và dùng nguồn điện ổn định. Chờ tải/xác minh, restart khi updater báo sẵn sàng. Sau reboot xác nhận version mới, launcher hoạt động, ROM/save/cấu hình vẫn còn. Nếu không boot hoặc mất điện giữa lúc áp dụng, ghi log UART, xác minh quay lui trước khi mở rộng. Không đánh dấu bản tốt chỉ vì server trả 200 hoặc updater báo tải xong.

### Dừng rollout và phục hồi

- **Gói lỗi trên server:** dừng công bố bằng cách khôi phục manifest cũ theo cùng cách atomic, không xóa vội pack. Việc hạ manifest **không tự downgrade** máy đã cập nhật.
- **Máy đã cập nhật:** dùng cơ chế rollback của updater khi đã xác minh trên máy thật. Nếu bản cập nhật không khởi động, cần xác nhận hook boot thực sự quay lui; không giả định test trên host bảo đảm phục hồi. Nếu phải ghi lại thẻ, sao lưu ROM/save/cấu hình còn đọc được trước, không ghi eMMC.
- **Gate trước release:** boot SD chắc chắn và trở lại stock khi tháo thẻ; Wi‑Fi ổn; từ chối khóa lạ và gói hỏng; tiếp tục sau mất mạng; mất điện khi stage/apply; tự quay lui khi launcher không xác nhận; thiếu dung lượng không phá bản cũ; ROM/save/cấu hình giữ nguyên. Chốt 2 GiB từ dung lượng thực của bản đang chạy, staged và rollback; không bỏ rollback để ép kích thước.
