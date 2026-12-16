#include "Platform.h"

#if defined(FNN_IOS)

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <AVFoundation/AVFoundation.h>
#import <objc/runtime.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fnn {

namespace {
std::string g_bundleResourceDir;
std::string g_documentsDir;
bool g_backingScaleSynced = false;

void ensureDirectoriesResolved() {
    if (!g_bundleResourceDir.empty() && !g_documentsDir.empty()) return;
    @autoreleasepool {
        NSString* resPath = [[NSBundle mainBundle] resourcePath];
        if (resPath != nil) {
            g_bundleResourceDir = [resPath UTF8String];
        }
        NSArray<NSString*>* paths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
        if (paths.count > 0) {
            g_documentsDir = [paths[0] UTF8String];
            std::error_code ec;
            std::filesystem::create_directories(g_documentsDir, ec);
        }
    }
}

UIWindow* findActiveKeyWindow() {
    UIWindow* target = nil;
    if (@available(iOS 13.0, *)) {
        for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
            if (scene.activationState == UISceneActivationStateForegroundActive &&
                [scene isKindOfClass:[UIWindowScene class]]) {
                UIWindowScene* ws = (UIWindowScene*)scene;
                for (UIWindow* w in ws.windows) {
                    if (w.isKeyWindow) {
                        target = w;
                        break;
                    }
                }
                if (target != nil) break;
                if (ws.windows.count > 0) {
                    target = ws.windows[0];
                    break;
                }
            }
        }
    }
    if (target == nil) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        target = UIApplication.sharedApplication.keyWindow;
#pragma clang diagnostic pop
    }
    return target;
}
} // namespace

void Platform::initialize() {
    ensureDirectoriesResolved();
    initAudioSession();
    setIdleTimerDisabled(true);
}

void Platform::initAudioSession() {
    @autoreleasepool {
        AVAudioSession* session = [AVAudioSession sharedInstance];
        NSError* err = nil;
        // SoloAmbient respects iPhone hardware Silent/Mute switch per Apple HIG, silences background apps,
        // and automatically routes 3D spatial audio to Speakers, Wired Headphones & AirPods/Bluetooth A2DP
        // (unlike Playback+AllowBluetoothA2DP which fails with AVAudioSessionErrorCodeIncompatibleCategory!).
        if (![session setCategory:AVAudioSessionCategorySoloAmbient withOptions:0 error:&err]) {
            err = nil;
            [session setCategory:AVAudioSessionCategoryPlayback withOptions:0 error:&err];
        }
        [session setPreferredSampleRate:44100.0 error:&err];
        [session setPreferredIOBufferDuration:0.0116 error:&err]; // ~512 frames @ 44.1kHz (zero pops/underruns)
        [session setActive:YES error:&err];

        static bool observerRegistered = false;
        if (!observerRegistered) {
            observerRegistered = true;
            [[NSNotificationCenter defaultCenter]
                addObserverForName:AVAudioSessionInterruptionNotification
                            object:session
                             queue:[NSOperationQueue mainQueue]
                        usingBlock:^(NSNotification* note) {
                            NSNumber* typeNum = note.userInfo[AVAudioSessionInterruptionTypeKey];
                            if (typeNum.unsignedIntegerValue == AVAudioSessionInterruptionTypeEnded) {
                                NSError* resumeErr = nil;
                                [[AVAudioSession sharedInstance] setActive:YES error:&resumeErr];
                            }
                        }];
            [[NSNotificationCenter defaultCenter]
                addObserverForName:AVAudioSessionRouteChangeNotification
                            object:session
                             queue:[NSOperationQueue mainQueue]
                        usingBlock:^(NSNotification* /*note*/) {
                            // Re-ensure audio session stays cleanly active across headphone / AirPods plug/unplug
                            NSError* routeErr = nil;
                            [[AVAudioSession sharedInstance] setActive:YES error:&routeErr];
                        }];
            [[NSNotificationCenter defaultCenter]
                addObserverForName:UIApplicationDidReceiveMemoryWarningNotification
                            object:nil
                             queue:[NSOperationQueue mainQueue]
                        usingBlock:^(NSNotification* /*note*/) {
                            std::ofstream log(Platform::savePath("crash_log.txt"), std::ios::app);
                            if (log.is_open()) {
                                log << "[iOS] UIApplicationDidReceiveMemoryWarningNotification received\n";
                            }
                        }];
        }
    }
}

bool Platform::isIOS() {
    return true;
}

bool Platform::isAndroid() {
    return false;
}

bool Platform::isMobile() {
    return true;
}

bool Platform::isTouchControlsEnabled() {
    return true;
}

void Platform::setDesktopTouchPreview(bool /*enabled*/) {
    // Always enabled on iOS
}

std::string Platform::assetPath(const std::string& relativePath) {
    ensureDirectoriesResolved();
    if (relativePath.empty() || relativePath[0] == '/') return relativePath;
    if (g_bundleResourceDir.empty()) return relativePath;
    return g_bundleResourceDir + "/" + relativePath;
}

bool Platform::readAssetFile(const std::string& path, std::string& outBytes) {
    outBytes.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    outBytes = ss.str();
    return true;
}

std::string Platform::savePath(const std::string& filename) {
    ensureDirectoriesResolved();
    if (filename.empty() || filename[0] == '/') return filename;
    if (g_documentsDir.empty()) return filename;
    return g_documentsDir + "/" + filename;
}

SafeAreaInsets Platform::getSafeAreaInsets() {
    SafeAreaInsets out{};
    @autoreleasepool {
        UIWindow* win = findActiveKeyWindow();
        if (win != nil) {
            UIEdgeInsets insets = UIEdgeInsetsZero;
            if (@available(iOS 11.0, *)) {
                insets = win.safeAreaInsets;
            }
            CGSize sz = win.bounds.size;
            if (sz.width > 1.0 && sz.height > 1.0) {
                out.left   = std::clamp(static_cast<float>(insets.left   / sz.width),  0.f, 0.12f);
                out.right  = std::clamp(static_cast<float>(insets.right  / sz.width),  0.f, 0.12f);
                out.top    = std::clamp(static_cast<float>(insets.top    / sz.height), 0.f, 0.12f);
                out.bottom = std::clamp(static_cast<float>(insets.bottom / sz.height), 0.f, 0.12f);
            }
        }
    }
    return out;
}

void Platform::triggerHaptic(HapticKind kind) {
    @autoreleasepool {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (kind == HapticKind::Light) {
                UIImpactFeedbackGenerator* gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
                [gen prepare];
                [gen impactOccurred];
            } else if (kind == HapticKind::Medium) {
                UIImpactFeedbackGenerator* gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
                [gen prepare];
                [gen impactOccurred];
            } else if (kind == HapticKind::Heavy) {
                UIImpactFeedbackGenerator* gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
                [gen prepare];
                [gen impactOccurred];
            } else {
                // Jumpscare: sharp heavy impact + error notification burst
                UIImpactFeedbackGenerator* gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
                [gen prepare];
                [gen impactOccurredWithIntensity:1.0];
                UINotificationFeedbackGenerator* notif = [[UINotificationFeedbackGenerator alloc] init];
                [notif prepare];
                [notif notificationOccurred:UINotificationFeedbackTypeError];
            }
        });
    }
}

void Platform::setIdleTimerDisabled(bool disabled) {
    @autoreleasepool {
        dispatch_async(dispatch_get_main_queue(), ^{
            UIApplication.sharedApplication.idleTimerDisabled = disabled ? YES : NO;
        });
    }
}

namespace {
BOOL fnnPrefersStatusBarHidden(id /*self*/, SEL /*_cmd*/) {
    return YES;
}
BOOL fnnPrefersHomeIndicatorAutoHidden(id /*self*/, SEL /*_cmd*/) {
    return YES;
}
UIRectEdge fnnPreferredScreenEdgesDeferringSystemGestures(id /*self*/, SEL /*_cmd*/) {
    return UIRectEdgeAll;
}

void applyRetinaScaleRecursive(UIView* view, CGFloat scale) {
    if (view == nil) return;
    view.contentScaleFactor = scale;
    if (view.layer != nil) {
        view.layer.contentsScale = scale;
        if ([view.layer isKindOfClass:[CAEAGLLayer class]]) {
            CAEAGLLayer* eagl = (CAEAGLLayer*)view.layer;
            eagl.opaque = YES;
            eagl.contentsScale = scale;
            [view setNeedsLayout];
            [view layoutIfNeeded];
        }
    }
    for (UIView* sub in view.subviews) {
        applyRetinaScaleRecursive(sub, scale);
    }
}

CAEAGLLayer* findEaglLayerRecursive(UIView* view) {
    if (view == nil) return nil;
    if (view.layer != nil && [view.layer isKindOfClass:[CAEAGLLayer class]]) {
        return (CAEAGLLayer*)view.layer;
    }
    for (UIView* sub in view.subviews) {
        if (CAEAGLLayer* found = findEaglLayerRecursive(sub)) return found;
    }
    return nil;
}
} // namespace

void Platform::configureNativeWindow() {
    @autoreleasepool {
        dispatch_async(dispatch_get_main_queue(), ^{
            UIWindow* win = findActiveKeyWindow();
            if (win == nil) return;

            CGFloat scale = [[UIScreen mainScreen] nativeScale];
            if (scale < 1.0) scale = [[UIScreen mainScreen] scale];
            if (scale < 1.0) scale = 2.0;

            // Ensure edge-to-edge full-screen bounds & Retina nativeScale on all EAGL/Metal views
            win.frame = [[UIScreen mainScreen] bounds];
            id appDel = UIApplication.sharedApplication.delegate;
            SEL setScaleSel = NSSelectorFromString(@"setBackingScaleFactor:");
            if (appDel != nil && [appDel respondsToSelector:setScaleSel]) {
                @try {
                    [appDel setValue:@(scale) forKey:@"backingScaleFactor"];
                    g_backingScaleSynced = true;
                } @catch (NSException*) {
                }
            }
            applyRetinaScaleRecursive(win, scale);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [[UIApplication sharedApplication] setStatusBarHidden:YES withAnimation:UIStatusBarAnimationNone];
#pragma clang diagnostic pop

            // Override root UIViewController (SFML SFViewController) to force hidden Status Bar & auto-hidden Home Bar
            UIViewController* vc = win.rootViewController;
            if (vc != nil) {
                static bool vcPatched = false;
                if (!vcPatched) {
                    vcPatched = true;
                    Class cls = [vc class];
                    class_replaceMethod(cls, @selector(prefersStatusBarHidden),
                                        (IMP)fnnPrefersStatusBarHidden, "B@:");
                    if (@available(iOS 11.0, *)) {
                        class_replaceMethod(cls, @selector(prefersHomeIndicatorAutoHidden),
                                            (IMP)fnnPrefersHomeIndicatorAutoHidden, "B@:");
                        class_replaceMethod(cls, @selector(preferredScreenEdgesDeferringSystemGestures),
                                            (IMP)fnnPreferredScreenEdgesDeferringSystemGestures, "Q@:");
                    }
                }
                [vc setNeedsStatusBarAppearanceUpdate];
                if (@available(iOS 11.0, *)) {
                    [vc setNeedsUpdateOfHomeIndicatorAutoHidden];
                    [vc setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
                }
            }
        });
    }
}

float Platform::getDisplayScale() {
    @autoreleasepool {
        CGFloat scale = [[UIScreen mainScreen] nativeScale];
        if (scale < 1.0) scale = [[UIScreen mainScreen] scale];
        return std::max(1.0f, static_cast<float>(scale));
    }
}

bool Platform::getBackingPixelSize(unsigned int& outW, unsigned int& outH) {
    @autoreleasepool {
        UIWindow* win = findActiveKeyWindow();
        if (win != nil) {
            if (CAEAGLLayer* eagl = findEaglLayerRecursive(win)) {
                CGFloat sc = std::max<CGFloat>(1.0, eagl.contentsScale);
                CGSize b = eagl.bounds.size;
                if (b.width > 1.0 && b.height > 1.0) {
                    outW = static_cast<unsigned int>(std::lround(b.width * sc));
                    outH = static_cast<unsigned int>(std::lround(b.height * sc));
                    return true;
                }
            }
            CGFloat sc = std::max<CGFloat>(1.0, win.contentScaleFactor);
            CGSize b = win.bounds.size;
            if (b.width > 1.0 && b.height > 1.0) {
                outW = static_cast<unsigned int>(std::lround(b.width * sc));
                outH = static_cast<unsigned int>(std::lround(b.height * sc));
                return true;
            }
        }
    }
    return false;
}

bool Platform::isBackingScaleSynced() {
    return g_backingScaleSynced;
}

void Platform::logMessage(const std::string& tag, const std::string& message) {
    std::ofstream out(savePath("crash_log.txt"), std::ios::app);
    if (out.is_open()) {
        out << "[" << tag << "] " << message << "\n";
    }
}

void Platform::setCrashStage(const char* /*stage*/) {
}

std::string Platform::consumeLastCrashSummary() {
    return {};
}

} // namespace fnn

#endif // defined(FNN_IOS)
