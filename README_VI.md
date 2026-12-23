# VidCore v0.1.0 — cách build Windows
1. Tạo repo riêng tên VidCore (không ghi đè VidUI/VidEditX).
2. Giải nén source, upload toàn bộ nội dung, nhất là .github/workflows/build.yml.
3. Vào Actions, workflow VidCore Windows x64, chạy Run workflow nếu cần.
4. Chờ build thư viện FFmpeg và test thật MP4. Lần đầu sẽ lâu do biên dịch deps.
5. Tải artifact VidCore-0.1.0-Windows-x64, giải nén ZIP bên trong vào thư mục mới.
6. PowerShell trong thư mục đó:
   .\VidCore-CLI.exe hardware
   .\VidCore-CLI.exe demo-export demo.mp4 --cpu
   .\VidCore-CLI.exe probe demo.mp4
   .\VidCore-CLI.exe thumbnail demo.mp4 1 preview.ppm
   .\VidCore-Benchmark.exe
7. Sau khi CPU pipeline chạy được, thử tạo demo2.mp4 không thêm --cpu.
   Không được coi D3D11VA/Quick Sync đã hoạt động chỉ vì có tên trong hardware.
8. Gửi log và kết quả cho người phát triển để benchmark trên Acer HD 620.
   Có thể thử .\VidCore-CLI.exe play-audio demo.mp4 nếu có thiết bị audio.

Chỉ có Windows Actions, hỗ trợ phát hiện Git SHA1/SHA256. Không cần sửa VidUI.
File .exe/.dll thật được tạo bởi GitHub Actions sau khi build thành công.
Bản source này đã kiểm thử core portable, chưa chạy Windows thực tế.
Chưa có zero-copy, chưa nối preview với VidUI, chưa có app VidEditX hoàn chỉnh.
