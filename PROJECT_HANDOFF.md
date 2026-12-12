# FIVE NIGHTS AT NIGHTMARES — Project Handoff & Technical History

Tài liệu này tổng hợp toàn bộ kiến trúc, cấu hình build, các hạng mục đã hoàn thiện và quy tắc làm việc của dự án **FIVE NIGHTS AT NIGHTMARES** để có thể tiếp tục phát triển liền mạch trên bất kỳ tài khoản hoặc phiên làm việc mới nào.

---

## 1. Thông tin chung & Quy tắc dự án
- **Tên game:** FIVE NIGHTS AT NIGHTMARES (`vBETA5`)
- **Nhà phát hành / Bản quyền:** `TREETIFY` (`Copyright (C) 2026 TREETIFY`)
- **Ngôn ngữ & Stack:** C++17, SFML 3.1.0 (Graphics, Audio, Window, System), OpenGL (Desktop GL)
- **Hệ thống Build:** CMake + Ninja, build tự động bản Windows `.exe` portable qua GitHub Actions (`.github/workflows/build-windows.yml`, runner `windows-latest`, MSYS2 `UCRT64`).
- **GitHub Remote hiện tại:** `https://github.com/trifi12/FNAF3D.git` (nhánh `main`)
- **Discord Application ID:** `1580667413198807236` (khai báo trong `include/DiscordRPC.h`)
- **Nguyên tắc bắt buộc khi nâng cấp:**
  - Nâng cấp trực tiếp trên codebase hiện có, **không tạo project mới**, **không tự ý thay thế các hệ thống đang hoạt động**, **không làm mất các tính năng đã hoàn thiện**.
  - Luôn tìm và sửa **nguyên nhân gốc** thay vì vá bề ngoài.
  - Phiên bản PC (`.exe`) và bản port Android (`.apk`) được tách riêng nhánh/chat để không làm hỏng bản PC đang ổn định.

---

## 2. Cấu trúc mã nguồn chính
| File | Vai trò |
| :--- | :--- |
| `src/main.cpp` | Entry point khởi chạy `fnn::Game`. |
| `include/Game.h`, `src/Game.cpp` | Vòng lặp chính, màn hình UI (Main Menu, Settings, Tutorial, Custom Night, Playing, Paused, Game Over, 6 AM), V-Sync, FPS Counter, Graphics Settings (`save_graphics.dat`), đồng bộ Discord Rich Presence. |
| `include/AIDirector.h`, `src/AIDirector.cpp` | Hệ thống AI Director trung tâm (vBETA4): lịch thức dậy theo giờ AM, Movement Opportunity độc lập cho 4 animatronic, chống đồng bộ (anti-sync stagger & threat budget) và Dynamic Tension 6 pha. |
| `include/Animatronics.h`, `src/Animatronics.cpp` | AI của 4 animatronic (Nightmare Freddy, Withered Bonnie, Nightmare Chica, Nightmare Foxy), crowd avoidance, Power Outage Hunt Mode, validate spawn Freddy, render 3D và tư thế tay/cơ thể. |
| `include/ObjModel.h`, `src/ObjModel.cpp` | Loader file `.obj`/`.mtl`, hệ thống pose & chuyển động 3 trục (`arm_l`, `arm_r`, `leg_l`, `leg_r`, `head`, `torso`, `jaw`). |
| `include/WorldMap.h`, `src/WorldMap.cpp` | Hình học bản đồ FNAF 1 Pizzeria, collider tường/cửa/đồ vật, hệ thống NavMesh 39 điểm (`Node 0–38`), raycast tầm nhìn, phản chiếu sàn (planar floor reflection). |
| `include/CameraSystem.h`, `src/CameraSystem.cpp` | Hệ thống camera giám sát, nút Flash, Shock, Wind Music Box, Reverse Music Box. |
| `include/AudioManager.h`, `src/AudioManager.cpp` | Quản lý âm thanh 3D và các bus âm lượng riêng biệt. |
| `include/DiscordRPC.h`, `src/DiscordRPC.cpp` | Tích hợp Discord Rich Presence qua Windows Named Pipe IPC (`\\.\pipe\discord-ipc-0..9`). |
| `resources/app.rc`, `resources/icon.ico` | Metadata Windows `.exe` (`TREETIFY`, `FIVE NIGHTS AT NIGHTMARES`) và icon chính `IDI_ICON1 = 1`. |
| `assets/textures/app_icon.png`, `assets/icon.ico` | Icon ứng dụng nguồn từ `FNANICON.jpg` (dùng cho `window_.setIcon()` và file `.ico`). |
| `TERMS_OF_SERVICE.md`, `PRIVACY_POLICY.md` | Tài liệu điều khoản và quyền riêng tư dùng cho Discord Developer Portal. |
| `.github/workflows/build-windows.yml` | Workflow GitHub Actions cài MSYS2 UCRT64 + SFML 3, compile Release và đóng gói `.exe` + DLLs + `assets/` thành artifact `FiveNightsAtNightmares`. |

---

## 3. Tóm tắt các hạng mục lớn đã hoàn thiện (theo lịch sử Git)

1. **Đồ họa, Map & NavMesh (`b4de6af`, `b7fb9c7`, `d400294`)**
   - Bổ sung phản chiếu sàn (Planar Floor Reflection), ánh sáng nảy (Ray Bounce Lighting), Graphics Quality preset và hệ thống 3 sao ở Main Menu.
   - Sửa khe hở phía trên cửa Office & Pirate Cove, chuẩn hóa UV tường theo world-space, chuyển `GL_LIGHT0` sang world-space.
   - Kiểm toán toàn bộ Map/NavMesh: bổ sung doorway portal nodes (`Node 31–38`, tổng `39` NavNodes), đưa số cạnh bị chặn từ `7` về **`0`** và số điểm khởi đầu bị kẹt về **`0 / 39`**.

2. **Tư thế Chica & Chuyển động Animatronic (`b7fb9c7`, `d400294`, `5ba5b9a`)**
   - Điều chỉnh tư thế hai cánh tay Chica mở tự nhiên (`armLSplayDeg = -8°`, `armRSplayDeg = -8°`), gắn khớp vai gọn, không khép cứng sát thân.
   - Nâng cấp `ObjModel::render()` cho khớp tay `arm_l`/`arm_r` chuyển động 3 trục: vung trước/sau (`swingX`), xoay sấp/ngửa (`twistY`) và độ mở vai động (`splayWave`) kèm chuyển động tự nhiên cho Freddy và Bonnie.
   - Foxy Stage 3 bước xuống sàn (`y = 0.0f`) đúng độ cao.

3. **Sửa hệ thống Spawn Freddy & Hunt Mode khi mất điện (`d400294`, `5ba5b9a`, `7bbee91`)**
   - Xây dựng hàm kiểm tra spawn hợp lệ cho Freddy (`pickValidFreddySpawnChecked`): kiểm tra khoảng trống 3+ hướng, kết nối NavMesh, khoảng cách an toàn với Office/người chơi và không kẹt tại CAM 8.
   - Sửa triệt để lỗi 4 animatronic **đi tại chỗ khi người chơi ngồi trong Hunt Mode (mất điện)**:
     - Giảm `kMinPlayerSep` từ `1.95f` xuống `1.05f` để không chặn kín hành lang `3.0m`, tự đổi `huntPatrolGoal_` ra xa khi người chơi ngồi gần (`dPlayer < 2.25f`).
     - Thu hẹp `blockingDist` trong `moveWithCrowdAvoidance` xuống `2.15f` và bật `|| powerOutage_` trong `separateAnimatronics()`.
     - Dùng tốc độ độc lập FPS (`actualSpeed > 0.25f`) kết hợp `recoverIfStuck()` mỗi `0.75s`.
     - Bỏ qua instant-kill trong `Game::update()` khi `powerOutage_ && playerCrouching`.

4. **Discord Rich Presence (`d400294`, `4560147`, `6dd4b67`, `64a53aa`)**
   - Tích hợp IPC không cần SDK ngoài, gắn App ID `1580667413198807236`.
   - Đã sửa lỗi race condition: chờ nhận sự kiện `"READY"` từ Discord (`handshakeReady_`) rồi mới gửi `SET_ACTIVITY`, đảm bảo hiển thị trạng thái đang chơi trên Discord.

5. **Icon Windows `.exe` & Cài đặt hiển thị (`4560147`, `2876b1d`, `5ba5b9a`, `973d2ca`, `cabb059`)**
   - Dùng hình `FNANICON.jpg` làm icon ứng dụng (không hiển thị logo overlay trong game).
   - Tạo lại `resources/icon.ico` & `assets/icon.ico` đúng chuẩn Win32 ICO: **32-bit BGRA DIB (`28000000`)** cho cỡ `16, 32, 48, 64, 128` và **PNG** cho cỡ `256×256`, kèm `#define IDI_ICON1 1` và `enable_language(RC)` trong `CMakeLists.txt`.
   - Nạp lại `window_.setIcon()` từ `assets/textures/app_icon.png` mỗi lần gọi `applyDisplayMode()`.
   - Thêm **V-Sync** (hàng 11, tắt sẽ mở giới hạn `240 FPS`) và **FPS Counter** (hàng 12, hiển thị `FPS: XX` góc trên phải) trong Settings, lưu vào `save_graphics.dat`.

6. **Đại tu toàn diện AI, Gameplay, Âm thanh 3D & Đồ họa (`vBETA4`)**
   - **AI Director & Movement Opportunity (`include/AIDirector.h`, `src/AIDirector.cpp`, `src/Animatronics.cpp`):** Thay toàn bộ timer đồng bộ bằng cơ hội di chuyển riêng có cooldown ngẫu nhiên, xác suất theo trạng thái/độ khó/đêm, lịch kích hoạt theo giờ AM (Night 1 dễ học: Bonnie 1 AM, Chica 2 AM, Freddy 3 AM, Foxy tắt; Night 2–6 leo thang mượt), anti-sync stagger & giới hạn số mối đe dọa cùng lúc (threat budget), và hệ thống **Dynamic Tension 6 pha** (`Calm`, `Suspicion`, `RisingTension`, `HighThreat`, `BriefRelief`, `RenewedPressure`). Thêm `fallbackHourTimer_` để Custom Night `Freddy=0` hoặc đầu Night 1 không bao giờ bị kẹt ở `12 AM`.
   - **Âm thanh gốc & 3D Spatial Audio (`src/AudioManager.cpp`, `assets/audio/`):** Tích hợp file gốc người dùng cung cấp (`breathing.wav` mono 17.88s, `heartbeat.wav` mono 11.01s) cho nhịp tim, hơi thở căng thẳng và tiếng thở 3D khi animatronic áp sát; chuyển `door_close.wav` sang mono 44.1kHz để OpenAL định hướng trái/phải chuẩn; bổ sung `AudioManager::setPaused()` khi nhấn `ESC` và sửa `triggerShock()` dọn sạch âm thanh camera/cửa.
   - **Smooth Flashlight (`include/Game.h`, `src/Game.cpp`):** Nội suy cường độ đèn pin bật/tắt & nhấp nháy mượt (`flashlightIntensity_`), quán tính lia tay theo chuột + nhịp thở nhẹ (`flashlightSwayYaw_`/`Pitch_`), viền sáng mềm hơn và nội suy mượt `GL_LIGHT2` bounce-light.
   - **Chuyển động Animatronic tự nhiên (`include/ObjModel.h`, `src/ObjModel.cpp`, `src/Animatronics.cpp`):** Đồng bộ `walkCycle` theo quãng đường di chuyển thực tế (hết trượt chân), thêm nhịp nhún trọng lượng khi đặt chân (`stepBobY`), độ trễ tự nhiên cho tay/đầu, nghiêng thân khi rẽ (`turnBankDeg`), nhịp thở/giật cơ khí nhẹ khi đứng yên; giữ nguyên tư thế tay Chica `-8°` và chặn teleport khi Chica `ReturningToKitchen` hoặc trong tầm nhìn người chơi.
   - **Bản đồ & Kết cấu (`src/WorldMap.cpp`, `src/ObjModel.cpp`):** Xóa sạch **11 cặp tường chồng nhau** (68 đoạn tường, **0** chồng lấn, **39/39** NavNodes liên thông không bị chặn), tách poster khỏi mặt tường `8mm` chống Z-fighting, sửa Z-fighting hộp Playroom, bật `generateMipmap()` cho toàn bộ texture bản đồ và model.
   - **UI, Custom Night & Cài đặt (`src/Game.cpp`, `src/DiscordRPC.cpp`):** Nâng cấp Custom Night với **5 preset**, nút bật/tắt **ON/OFF** từng animatronic, **RANDOMIZE**, **RESET (10)** và kiểm tra hợp lệ khi Start; giữ nguyên điều khiển camera `1–9, 0` + click bản đồ (không thêm Q/E hay cuộn chuột); sửa hitbox chuột Settings hàng 6–12 (bao gồm V-Sync & FPS Counter), lưu thêm `displayMode_` và `mouseSens_` vào `save_graphics.dat`; dời FPS Counter Main Menu xuống `y=44` tránh đè chữ; thêm Night Summary ở màn Game Over và reset `handshakeReady_` trong `DiscordRPC::closePipe()`.


7. **Đại tu Freddy Hunt, Chica Shutdown, Custom Night 3D & Sửa lỗi Gameplay (`vBETA5`)**
   - **Loại bỏ hoàn toàn Freddy Repel cũ & Đồng hồ 6 phút thống nhất (`include/Game.h`, `src/Game.cpp`, `include/Animatronics.h`, `src/Animatronics.cpp`):** Xóa sạch `kFreddyInterval`, `freddyCycleTimer_`, `freddyRewardedHour`, `fallbackHourTimer_`, HUD `FREDDY IN / HUNTING`, thống kê `FREDDY REPELS` và hướng dẫn `+1 Hour` cũ. Thay bằng đồng hồ **6 phút thống nhất** (`kSecondsPerHour = 60.0f`, `12 AM → 6 AM`, dừng hoàn toàn khi Pause và tiếp tục chuẩn xác khi Resume); repel Freddy không còn cộng giờ.
   - **Freddy Hunt State Machine mới (6 chiến thuật + 60s phòng thủ + 10s cảnh báo nội bộ):** Kích hoạt cơ hội encounter mỗi mốc AM (`1 AM..5 AM`), đảm bảo duy nhất 1 instance Freddy (hoãn nếu encounter trước chưa kết thúc), di chuyển hoàn toàn qua NavMesh với 6 chiến thuật (`LeftDoorApproach`, `RightDoorApproach`, `RoamingHunt`, `Stalking`, `IndirectApproach`, `WaitingAmbush`). Hết 60 giây phòng thủ nội bộ sẽ chuyển sang `FailureWarning` (đếm ngược 10 giây nội bộ không hiển thị số/thanh trên UI: đèn pin nhấp nháy yếu dần, nhịp tim & hơi thở tăng mạnh) rồi kích hoạt jumpscare đúng 1 lần.
   - **Chica Shutdown & Activation mượt (`src/Animatronics.cpp`, `src/ObjModel.cpp`):** Khi chưa active theo lịch, Chica đứng góc bếp `{27.2, 20.6}` đầu cúi `+32°`, cổ/thân hơi gục `+8.5°`, mắt tắt (`eyeGlow = 0`), tay thả lỏng, đứng yên không hút Music Box. Khi kích hoạt, `chicaActiveBlend_` chuyển mượt trong ~3 giây (nâng đầu, mở sáng mắt dần) rồi hoạt động bình thường.
   - **Sửa Cupcake vs. Power Outage / Hunt Mode:** Thiết lập ưu tiên sự kiện rõ ràng — khi Power Outage bắt đầu (`setPowerOutage(true)`), hủy ngay mọi Cupcake đang hoạt động/đang chờ, chặn nhấp nháy đèn pin giả và thêm `cupcakeCooldown_`.
   - **Sửa Flashlight Reserve Persistence:** Tách rõ `flashlightBattery_` (pin đang dùng `0–100%`), `reserveBatteries_` (dự phòng trong đêm) và `savedReserveBatteries_` (lưu trong `save_progress.dat`). Chỉ commit lưu khi thắng `6 AM` ở chiến dịch (Retry/thoát giữa chừng sẽ khôi phục đúng số dự phòng đầu đêm, Custom Night không làm hỏng save chiến dịch).
   - **Thiết kế lại Custom Night 3D + Phản ứng trực quan theo AI Level (`0–20`):** Bố cục 4 cột chân dung chuẩn phong cách kinh dị (`Freddy | Bonnie | Chica | Foxy`) với **model 3D thật** render trực tiếp qua OpenGL `glViewport`, phản ứng mượt theo 6 ngưỡng AI (`0` ngủ/tắt nguồn → `1–5` thức tỉnh → `6–10` cảnh giác → `11–15` hung hăng → `16–19` thù địch → `20` cực nguy hiểm) với ánh sáng đỏ tăng dần ngay trong hốc mắt gốc (`ObjModel::render` `eyeGlow`), kèm 5 preset, `RANDOM`, `RESET` (về 0), `READY` và chú thích độ khó.
   - **Cân chỉnh Heartbeat & Breathing (`src/AudioManager.cpp`):** Tăng độ rõ tiếng thở theo Dynamic Tension, tự động hạ nhẹ tiếng thở người chơi khi tiếng thở 3D animatronic đang phát sát bên để tránh chồng âm, đẩy nhịp tim mượt theo 3 ngưỡng nguy hiểm và đồng bộ chặt với Volume Settings + Pause/Resume.


---

## 4. Hướng dẫn nhanh khi tiếp tục ở tài khoản/máy mới
1. **Đẩy code lên GitHub:**
   ```bash
   git push -u origin main --force-with-lease
   ```
   *(Nếu chuyển sang repo GitHub mới: `git remote set-url origin https://github.com/<user-moi>/<repo-moi>.git` rồi `git push -u origin main`.)*
2. **Tải bản `.exe`:** Vào tab **Actions** trên GitHub → chọn lần chạy mới nhất của **Build FiveNightsAtNightmares (.exe)** → tải artifact `FiveNightsAtNightmares`.
3. **Làm việc tiếp trên tài khoản Gemini mới:** Upload file `FiveNightsAtNightmares.zip` (hoặc gửi link repo) và nhắc AI đọc `PROJECT_HANDOFF.md` trước khi chỉnh sửa.
