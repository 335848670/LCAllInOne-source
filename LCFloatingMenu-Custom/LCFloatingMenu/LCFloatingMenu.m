
// Slim white-dot build: mount + single-tap home + double-tap multitask cards + drag.
// All other FloatingMenu features removed (not hidden).
#import <UIKit/UIKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <math.h>
#import "../LCOrbit/Core/LCOrbitCore.h"
#import "../LCOrbit/Core/LCOrbitHost.h"
#import "../LCOrbit/Core/LCOrbitStorage.h"
#import "../LCOrbit/Core/LCOrbitOverlayManager.h"
#import "../LCOrbit/Core/LCOrbitGuestService.h"
#import "../LCOrbit/Core/LCOrbitMultitask.h"
#import "../LCOrbit/Core/LCOrbitTaskSwitcher.h"

static inline CGFloat Clamp(CGFloat x, CGFloat a, CGFloat b) { return fmax(a,fmin(b,x)); }
static LCOrbitPreferences *HostDefaults(void) { return [LCOrbitStorage preferences]; }
static NSString *Pref(NSString *key) { return [LCOrbitStorage key:key forModule:@"LCFloatingMenu"]; }
static BOOL BoolPref(NSString *key,BOOL def) {
    id v=[HostDefaults() objectForKey:Pref(key)];
    return v?[v boolValue]:def;
}
static CGFloat FloatPref(NSString *key,CGFloat def) {
    id v=[HostDefaults() objectForKey:Pref(key)];
    return v?[v doubleValue]:def;
}
static void SetPref(NSString *key,id value) {
    if(value) [HostDefaults() setObject:value forKey:Pref(key)];
    else [HostDefaults() removeObjectForKey:Pref(key)];
}
// Continuous sliders fire many times per second and every SetPref
// rewrites the whole config JSON (+ backup) under a file lock, which
// made dragging the size/flash sliders stutter. Coalesce writes:
// only the last value within 0.35s is persisted.
static NSMutableDictionary<NSString *,NSNumber *> *FMPrefWriteGenerations=nil;
static void SetPrefDebounced(NSString *key,id value) {
    if(!FMPrefWriteGenerations) FMPrefWriteGenerations=[NSMutableDictionary dictionary];
    NSUInteger generation=FMPrefWriteGenerations[key].unsignedIntegerValue+1;
    FMPrefWriteGenerations[key]=@(generation);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.35*NSEC_PER_SEC)),
                   dispatch_get_main_queue(),^{
        if(FMPrefWriteGenerations[key].unsignedIntegerValue==generation)
            SetPref(key,value);
    });
}
static BOOL FMHostUI(void) { return [LCOrbitHost isHostUI]; }
static NSString *GuestID(void) { return [LCOrbitHost guestIdentifier]; }
static void FMSwizzle(Class cls, SEL orig, SEL swiz) {
    Method origMethod = class_getInstanceMethod(cls, orig);
    Method swizMethod = class_getInstanceMethod(cls, swiz);
    if(!origMethod || !swizMethod) return;
    if(class_addMethod(cls, orig, method_getImplementation(swizMethod), method_getTypeEncoding(swizMethod))) {
        class_replaceMethod(cls, swiz, method_getImplementation(origMethod), method_getTypeEncoding(origMethod));
    } else {
        method_exchangeImplementations(origMethod, swizMethod);
    }
}

static NSInteger FMCurrentAppScenePreset(void) {
    NSString *gid = GuestID();
    if (!gid.length || !BoolPref([@"override." stringByAppendingString:gid], NO)) return 0;
    id v = [HostDefaults() objectForKey:Pref([@"scenePreset." stringByAppendingString:gid])];
    return [v isKindOfClass:NSNumber.class] ? [v integerValue] : 0;
}


static BOOL FMShouldEnforceScreenAwake(void) {
    NSInteger preset = FMCurrentAppScenePreset();
    BOOL awake = (preset == 1) || (preset == 2);
    if(!awake) return NO;
    if(UIApplication.sharedApplication.applicationState != UIApplicationStateActive) return NO;
    if(@available(iOS 13.0, *)) {
        for(UIScene *s in UIApplication.sharedApplication.connectedScenes) {
            if([s isKindOfClass:UIWindowScene.class] &&
               s.activationState == UISceneActivationStateForegroundActive) {
                return YES;
            }
        }
        return NO;
    }
    return YES;
}

@interface UIApplication (FMScreenAwakeGuard)
- (void)fm_setIdleTimerDisabled:(BOOL)disabled;
@end

@implementation UIApplication (FMScreenAwakeGuard)
- (void)fm_setIdleTimerDisabled:(BOOL)disabled {
    if(FMShouldEnforceScreenAwake()) {
        [self fm_setIdleTimerDisabled:YES];
        return;
    }
    [self fm_setIdleTimerDisabled:disabled];
}
@end

static void FMEnsureWindowOrientationLayout(void);

static BOOL FMUnlockOrientation(void) {
    return BoolPref(@"unlockOrientation", YES) || (FMCurrentAppScenePreset() == 2);
}
static UIInterfaceOrientationMask FMUnlockedSupportedOrientations(void) {
    if(BoolPref(@"lockBanRightLandscape", YES)) {
        // 默认锁定禁止右横屏（仅左横屏与竖屏）
        return (UIInterfaceOrientationMaskPortrait | UIInterfaceOrientationMaskLandscapeRight);
    }
    // 关闭锁定禁止右横屏后，支持左横屏、右横屏与竖屏
    return (UIInterfaceOrientationMaskPortrait | UIInterfaceOrientationMaskLandscapeRight | UIInterfaceOrientationMaskLandscapeLeft);
}
static UIInterfaceOrientationMask FMCurrentSupportedOrientations(UIViewController *vc) {
    if(!FMUnlockOrientation()) return UIInterfaceOrientationMaskPortrait;
    return FMUnlockedSupportedOrientations();
}

@interface UIViewController (FMOrientationUnlock)
- (UIInterfaceOrientationMask)fm_supportedInterfaceOrientations;
- (UIInterfaceOrientationMask)fm___supportedInterfaceOrientations;
- (UIInterfaceOrientationMask)fm__supportedInterfaceOrientations;
- (UIInterfaceOrientation)fm_preferredInterfaceOrientationForPresentation;
- (BOOL)fm_shouldAutorotate;
- (BOOL)fm_shouldAutorotateToInterfaceOrientation:(NSInteger)orientation;
- (void)fm_viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator;
@end

@implementation UIViewController (FMOrientationUnlock)
// Unlock off (explicit pref, no scene preset): defer to the original
// implementation instead of forcing portrait on every view controller.
// shouldAutorotate/preferred already deferred; supported did not, so
// turning unlock off still overrode each app's own orientation mask.
// Default-on behaviour is unchanged.
- (UIInterfaceOrientationMask)fm_supportedInterfaceOrientations {
    if(!FMUnlockOrientation()) return [self fm_supportedInterfaceOrientations];
    return FMUnlockedSupportedOrientations();
}
- (UIInterfaceOrientationMask)fm___supportedInterfaceOrientations {
    if(!FMUnlockOrientation()) return [self fm___supportedInterfaceOrientations];
    return FMUnlockedSupportedOrientations();
}
- (UIInterfaceOrientationMask)fm__supportedInterfaceOrientations {
    if(!FMUnlockOrientation()) return [self fm__supportedInterfaceOrientations];
    return FMUnlockedSupportedOrientations();
}
- (UIInterfaceOrientation)fm_preferredInterfaceOrientationForPresentation {
    if(BoolPref(@"unlockOrientation", YES)) {
        UIDeviceOrientation dev = UIDevice.currentDevice.orientation;
        if(dev == UIDeviceOrientationLandscapeLeft) {
            return UIInterfaceOrientationLandscapeRight;
        }
        if(!BoolPref(@"lockBanRightLandscape", YES) && dev == UIDeviceOrientationLandscapeRight) {
            return UIInterfaceOrientationLandscapeLeft;
        }
        return UIInterfaceOrientationPortrait;
    }
    return [self fm_preferredInterfaceOrientationForPresentation];
}
- (BOOL)fm_shouldAutorotate {
    if(BoolPref(@"unlockOrientation", YES)) {
        return YES;
    }
    return [self fm_shouldAutorotate];
}
- (BOOL)fm_shouldAutorotateToInterfaceOrientation:(NSInteger)orientation {
    if(BoolPref(@"unlockOrientation", YES)) {
        if(orientation == UIInterfaceOrientationPortrait || orientation == UIInterfaceOrientationLandscapeRight) {
            return YES;
        }
        if(!BoolPref(@"lockBanRightLandscape", YES) && orientation == UIInterfaceOrientationLandscapeLeft) {
            return YES;
        }
        return NO;
    }
    return [self fm_shouldAutorotateToInterfaceOrientation:orientation];
}
- (void)fm_viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
    [self fm_viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
    if(BoolPref(@"unlockOrientation", YES)) {
        if(coordinator) {
            [coordinator animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext> _Nonnull context) {
                FMEnsureWindowOrientationLayout();
            } completion:^(id<UIViewControllerTransitionCoordinatorContext> _Nonnull context) {
                FMEnsureWindowOrientationLayout();
            }];
        } else {
            FMEnsureWindowOrientationLayout();
        }
    }
}
@end

// ---- Keep the bottom swipe-up from exiting the host ----
// iOS pre-empts a swipe starting at the very bottom edge before
// the app sees it: swipe up = leave the host for the iOS home
// screen, swipe up + pause = iOS app switcher. That is exactly
// the native gesture scheme's input, so inside a guest (or on
// the card page) the first swipe must reach the plugin instead.
// The sanctioned mechanism is edge deferral
// (preferredScreenEdgesDeferringSystemGestures): with the bottom
// edge deferred, the first swipe is delivered to the app and
// only a second swipe invokes the system gesture. Two catches:
//  - prefersHomeIndicatorAutoHidden=YES overrides deferral
//    (the two do not combine), so while deferring we also force
//    the indicator not to auto-hide; it just dims, and our own
//    bar sits in the same place.
//  - containers (nav/tab/SwiftUI hosting) delegate the query to
//    a child via childFor..., and a leaf that overrides either
//    preference would win. While deferring, childFor... returns
//    nil so the container's own (swizzled) answer is used.
// Deferral is on only while the home-strip gesture is live
// (guest foreground / card page / classic guest). On the host
// desktop it is off, so leaving the host stays one normal swipe.
static BOOL FMDeferBottomSystemGesture=NO;

@interface UIViewController (FMSystemGestureDeferral)
- (UIRectEdge)fm_preferredScreenEdgesDeferringSystemGestures;
- (UIViewController *)fm_childForScreenEdgesDeferringSystemGestures;
- (BOOL)fm_prefersHomeIndicatorAutoHidden;
- (UIViewController *)fm_childForHomeIndicatorAutoHidden;
@end

@implementation UIViewController (FMSystemGestureDeferral)
- (UIRectEdge)fm_preferredScreenEdgesDeferringSystemGestures {
    UIRectEdge edges=[self fm_preferredScreenEdgesDeferringSystemGestures];
    if(FMDeferBottomSystemGesture) edges|=UIRectEdgeBottom|UIRectEdgeLeft|UIRectEdgeRight;
    return edges;
}
- (UIViewController *)fm_childForScreenEdgesDeferringSystemGestures {
    if(FMDeferBottomSystemGesture) return nil;
    return [self fm_childForScreenEdgesDeferringSystemGestures];
}
- (BOOL)fm_prefersHomeIndicatorAutoHidden {
    if(FMDeferBottomSystemGesture) return NO;
    return [self fm_prefersHomeIndicatorAutoHidden];
}
- (UIViewController *)fm_childForHomeIndicatorAutoHidden {
    if(FMDeferBottomSystemGesture) return nil;
    return [self fm_childForHomeIndicatorAutoHidden];
}
@end

static void FMSetNeedsSystemGestureUpdate(UIViewController *vc) {
    if(!vc) return;
    [vc setNeedsUpdateOfScreenEdgesDeferringSystemGestures];
    [vc setNeedsUpdateOfHomeIndicatorAutoHidden];
    for(UIViewController *child in vc.childViewControllers)
        FMSetNeedsSystemGestureUpdate(child);
    if(vc.presentedViewController)
        FMSetNeedsSystemGestureUpdate(vc.presentedViewController);
}

// Flip deferral and make the system re-ask. Without the
// setNeedsUpdate calls the cached answer from before the guest
// came forward would keep applying and the first swipe would
// still exit the host.
static void FMUpdateSystemGestureDeferral(BOOL active) {
    // Re-notify (throttled) even when the flag is unchanged: a guest
    // window created after deferral turned on, or a root VC swapped
    // during guest launch, otherwise keeps the system's cached
    // no-deferral answer and the first swipe still exits the host.
    static NSTimeInterval lastNotify=0;
    NSTimeInterval now=CFAbsoluteTimeGetCurrent();
    if(FMDeferBottomSystemGesture==active && (!active || now-lastNotify<1.0)) return;
    FMDeferBottomSystemGesture=active;
    lastNotify=now;
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(![scene isKindOfClass:UIWindowScene.class]) continue;
        for(UIWindow *window in ((UIWindowScene *)scene).windows)
            FMSetNeedsSystemGestureUpdate(window.rootViewController);
    }
}

static UIInterfaceOrientationMask FMHooked_appDelegate_supportedInterfaceOrientations(id self, SEL _cmd, UIApplication *application, UIWindow *window) {
    if(BoolPref(@"unlockOrientation", YES)) {
        return FMCurrentSupportedOrientations(nil);
    }
    SEL origSel = NSSelectorFromString(@"fm_orig_supportedInterfaceOrientationsForWindow:");
    if([self respondsToSelector:origSel]) {
        return ((UIInterfaceOrientationMask(*)(id, SEL, id, id))objc_msgSend)(self, origSel, application, window);
    }
    return UIInterfaceOrientationMaskPortrait;
}

static void FMHookAppDelegate(id<UIApplicationDelegate> delegate) {
    if(!delegate) return;
    Class cls = [delegate class];
    SEL sel = @selector(application:supportedInterfaceOrientationsForWindow:);
    SEL origSel = NSSelectorFromString(@"fm_orig_supportedInterfaceOrientationsForWindow:");
    if([cls instancesRespondToSelector:origSel]) return;
    Method origMethod = class_getInstanceMethod(cls, sel);
    if(origMethod) {
        class_addMethod(cls, origSel, method_getImplementation(origMethod), method_getTypeEncoding(origMethod));
        method_setImplementation(origMethod, (IMP)FMHooked_appDelegate_supportedInterfaceOrientations);
    } else {
        class_addMethod(cls, sel, (IMP)FMHooked_appDelegate_supportedInterfaceOrientations, "Q@:@@");
    }
}

@interface UIApplication (FMOrientationUnlock)
- (void)fm_setDelegate:(id<UIApplicationDelegate>)delegate;
- (UIInterfaceOrientationMask)fm_supportedInterfaceOrientationsForWindow:(UIWindow *)window;
@end

@implementation UIApplication (FMOrientationUnlock)
- (void)fm_setDelegate:(id<UIApplicationDelegate>)delegate {
    if(delegate) FMHookAppDelegate(delegate);
    [self fm_setDelegate:delegate];
}
- (UIInterfaceOrientationMask)fm_supportedInterfaceOrientationsForWindow:(UIWindow *)window {
    if(BoolPref(@"unlockOrientation", YES)) {
        return FMCurrentSupportedOrientations(nil);
    }
    return [self fm_supportedInterfaceOrientationsForWindow:window];
}
@end

static void FMEnsureWindowOrientationLayout(void) {
    if(!BoolPref(@"unlockOrientation", YES)) return;
    static BOOL isEnsuring = NO;
    if(isEnsuring) return;
    isEnsuring = YES;
    
    @try {
        UIScreen *screen = UIScreen.mainScreen;
        if(!screen) { isEnsuring = NO; return; }
        CGSize screenSize = screen.bounds.size;
        CGFloat portraitW = MIN(screenSize.width, screenSize.height);
        CGFloat portraitH = MAX(screenSize.width, screenSize.height);
        
        BOOL isLandscape = NO;
        BOOL sceneKnown = NO;
        BOOL allowRightLandscape = !BoolPref(@"lockBanRightLandscape", YES);
        if(@available(iOS 13.0, *)) {
            for(UIScene *s in UIApplication.sharedApplication.connectedScenes) {
                if([s isKindOfClass:UIWindowScene.class] && s.activationState == UISceneActivationStateForegroundActive) {
                    UIInterfaceOrientation orient = ((UIWindowScene *)s).interfaceOrientation;
                    if(orient != UIInterfaceOrientationUnknown) sceneKnown = YES;
                    if(orient == UIInterfaceOrientationLandscapeRight || (allowRightLandscape && orient == UIInterfaceOrientationLandscapeLeft)) {
                        isLandscape = YES;
                        break;
                    }
                }
            }
        }
        // Scene orientation is authoritative: returning from a
        // landscape video to the portrait host while the phone is
        // still sideways must not force host windows to landscape
        // bounds (grid built landscape-sized on a portrait screen,
        // native list below). Device orientation is only a
        // fallback when no scene orientation is known.
        UIDeviceOrientation devOrient = UIDevice.currentDevice.orientation;
        BOOL devicePortrait = (devOrient == UIDeviceOrientationPortrait ||
                               devOrient == UIDeviceOrientationPortraitUpsideDown);
        // Phone physically upright: never force any window to
        // landscape bounds. A landscape guest scene kept alive
        // behind the portrait host still reported foreground-
        // active landscape here, and the upright notification
        // re-forced the host window to landscape size -- grid
        // built landscape-wide on the portrait screen, icons on
        // the right half (user report, repeated).
        if(devicePortrait) isLandscape = NO;
        if(!isLandscape && !sceneKnown && !devicePortrait) {
            if(devOrient == UIDeviceOrientationLandscapeLeft || (allowRightLandscape && devOrient == UIDeviceOrientationLandscapeRight)) {
                isLandscape = YES;
            }
        }
        
        // 竖屏通常不干涉 Window 布局；但横屏时下面曾强制把
        // window/root 改成横屏 bounds，回竖屏若不恢复，窗口仍是
        // 横屏尺寸：底栏被挤出屏幕、已打开的客体窗口不见。
        // 只在窗口仍明显是横屏尺寸时恢复一次竖屏 bounds。
        if(!isLandscape) {
            CGRect portraitBounds = CGRectMake(0, 0, portraitW, portraitH);
            BOOL restored = NO;
            for(UIScene *s in UIApplication.sharedApplication.connectedScenes) {
                if(![s isKindOfClass:UIWindowScene.class]) continue;
                if(((UIWindowScene *)s).interfaceOrientation != UIInterfaceOrientationPortrait &&
                   ((UIWindowScene *)s).interfaceOrientation != UIInterfaceOrientationPortraitUpsideDown) continue;
                for(UIWindow *w in ((UIWindowScene *)s).windows) {
                    // Only host/guest windows (normal level) get
                    // resized. Overlay/multitask/cover windows live
                    // above normal; the old class-name exclusion
                    // named a class that does not exist
                    // (LCOrbitOverlayWindow vs the real
                    // LCOrbitPassThroughWindow), so the ball and
                    // card windows were being resized too.
                    if(w.windowLevel != UIWindowLevelNormal) continue;
                    if(w.bounds.size.width <= w.bounds.size.height) continue;
                    w.frame = portraitBounds;
                    w.bounds = portraitBounds;
                    UIViewController *root = w.rootViewController;
                    if(root && root.isViewLoaded &&
                       ![root isKindOfClass:NSClassFromString(@"LCOrbitOverlayController")] &&
                       ![root isKindOfClass:NSClassFromString(@"FMSettingsRootController")]) {
                        root.view.frame = portraitBounds;
                        root.view.bounds = portraitBounds;
                        [root.view setNeedsLayout];
                    }
                    restored = YES;
                }
            }
            isEnsuring = NO;
            if(restored) {
                // 尺寸恢复后再重排客体 hosting 并同步原生表面，
                // 把旋转中被临时隐藏的底栏/客体恢复显示。
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    [LCOrbitMultitask refreshPresentation];
                });
            }
            return;
        }
        
        CGRect targetBounds = CGRectMake(0, 0, portraitH, portraitW);
        CGFloat targetW = targetBounds.size.width;
        CGFloat targetH = targetBounds.size.height;
        
        NSMutableArray<UIWindow *> *windows = [NSMutableArray array];
        if(@available(iOS 13.0, *)) {
            for(UIScene *s in UIApplication.sharedApplication.connectedScenes) {
                if(![s isKindOfClass:UIWindowScene.class]) continue;
                // Only windows of a scene that is itself landscape
                // get landscape bounds. Resizing every scene's
                // windows made a landscape video guest force the
                // portrait host window to landscape size too, and
                // the grid then built landscape-wide after return.
                // Unknown-orientation scenes keep the old fallback
                // (device-landscape with no scene signal at all).
                UIInterfaceOrientation orient = ((UIWindowScene *)s).interfaceOrientation;
                BOOL sceneLandscape = (orient == UIInterfaceOrientationLandscapeRight ||
                    (allowRightLandscape && orient == UIInterfaceOrientationLandscapeLeft));
                if(sceneLandscape || !sceneKnown) {
                    [windows addObjectsFromArray:((UIWindowScene *)s).windows];
                }
            }
        }
        if(windows.count == 0) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [windows addObjectsFromArray:UIApplication.sharedApplication.windows];
#pragma clang diagnostic pop
        }
        
        for(UIWindow *w in windows) {
            if(w.windowLevel != UIWindowLevelNormal) continue;
            if(fabs(w.bounds.size.width - targetW) > 1.0 || fabs(w.bounds.size.height - targetH) > 1.0) {
                w.frame = targetBounds;
                w.bounds = targetBounds;
                UIViewController *root = w.rootViewController;
                if(root && root.isViewLoaded) {
                    if([root isKindOfClass:NSClassFromString(@"LCOrbitOverlayController")]) continue;
                    if([root isKindOfClass:NSClassFromString(@"FMSettingsRootController")]) continue;
                    root.view.frame = targetBounds;
                    root.view.bounds = targetBounds;
                    [root.view setNeedsLayout];
                }
            }
        }
    } @catch(NSException *e) {
    }
    
    isEnsuring = NO;
}

@interface UIWindow (FMOrientationLayout)
- (void)fm_layoutSubviews;
@end

@implementation UIWindow (FMOrientationLayout)
- (void)fm_layoutSubviews {
    [self fm_layoutSubviews];
    if(self.windowLevel != UIWindowLevelNormal) return;
    // layoutSubviews fires constantly (every animation frame);
    // each BoolPref stats config.json and copies the whole
    // preference dictionary. These two switches have no UI in
    // the slim build, so re-read at most once a second.
    static BOOL unlockOrientation=YES, allowRightLandscape=NO;
    static NSTimeInterval prefReadAt=0;
    NSTimeInterval now=CFAbsoluteTimeGetCurrent();
    if(now-prefReadAt>1.0) {
        prefReadAt=now;
        unlockOrientation=BoolPref(@"unlockOrientation", YES);
        allowRightLandscape=!BoolPref(@"lockBanRightLandscape", YES);
    }
    if(!unlockOrientation) return;

    BOOL isLandscape = NO;
    BOOL sceneKnown = NO;
    if(@available(iOS 13.0, *)) {
        UIWindowScene *scene = self.windowScene;
        if(scene) {
            UIInterfaceOrientation orient = scene.interfaceOrientation;
            if(orient != UIInterfaceOrientationUnknown) sceneKnown = YES;
            if(orient == UIInterfaceOrientationLandscapeRight || (allowRightLandscape && orient == UIInterfaceOrientationLandscapeLeft)) {
                isLandscape = YES;
            }
        }
    }
    UIDeviceOrientation devOrient = UIDevice.currentDevice.orientation;
    if(devOrient == UIDeviceOrientationPortrait ||
       devOrient == UIDeviceOrientationPortraitUpsideDown) {
        // Phone upright: never force landscape from layout. The
        // grid restores the host window to portrait itself; a
        // stuck-landscape scene here otherwise re-forced it on
        // every layout pass after a landscape-video return.
        return;
    }
    if(!isLandscape && !sceneKnown) {
        if(devOrient == UIDeviceOrientationLandscapeLeft || (allowRightLandscape && devOrient == UIDeviceOrientationLandscapeRight)) {
            isLandscape = YES;
        }
    }
    // 竖屏下只在窗口仍是横屏尺寸（回竖屏未恢复）时触发恢复，
    // 正常竖屏布局不干涉，避免 layout 循环。
    if(!isLandscape && self.bounds.size.width <= self.bounds.size.height) return;
    // Landscape with this window already at the scene's landscape
    // size: nothing to fix here. layoutSubviews fires constantly
    // during animations, and every pass otherwise rescanned every
    // scene/window (plus several preference reads). A stale window
    // still triggers the full pass from its own layout, and the
    // orientation/transition notifications call it unconditionally.
    if(isLandscape && self.windowScene) {
        CGSize sceneSize=self.windowScene.coordinateSpace.bounds.size;
        if(fabs(self.bounds.size.width-sceneSize.width)<=1.0 &&
           fabs(self.bounds.size.height-sceneSize.height)<=1.0) return;
    }

    FMEnsureWindowOrientationLayout();
}
@end

static void FMInstallOrientationHooks(void) {
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        [[UIDevice currentDevice] beginGeneratingDeviceOrientationNotifications];
        
        FMSwizzle(UIViewController.class, @selector(supportedInterfaceOrientations), @selector(fm_supportedInterfaceOrientations));
        SEL dunder = NSSelectorFromString(@"__supportedInterfaceOrientations");
        if(class_getInstanceMethod(UIViewController.class, dunder)) {
            FMSwizzle(UIViewController.class, dunder, @selector(fm___supportedInterfaceOrientations));
        }
        SEL single = NSSelectorFromString(@"_supportedInterfaceOrientations");
        if(class_getInstanceMethod(UIViewController.class, single)) {
            FMSwizzle(UIViewController.class, single, @selector(fm__supportedInterfaceOrientations));
        }
        FMSwizzle(UIViewController.class, @selector(preferredInterfaceOrientationForPresentation), @selector(fm_preferredInterfaceOrientationForPresentation));
        FMSwizzle(UIViewController.class, @selector(shouldAutorotate), @selector(fm_shouldAutorotate));
        SEL shouldTo = NSSelectorFromString(@"shouldAutorotateToInterfaceOrientation:");
        if(class_getInstanceMethod(UIViewController.class, shouldTo)) {
            FMSwizzle(UIViewController.class, shouldTo, @selector(fm_shouldAutorotateToInterfaceOrientation:));
        }
        FMSwizzle(UIViewController.class, @selector(viewWillTransitionToSize:withTransitionCoordinator:), @selector(fm_viewWillTransitionToSize:withTransitionCoordinator:));
        // Bottom-edge system-gesture deferral (see
        // FMSystemGestureDeferral above): without it a swipe up
        // from the bottom edge exits the host before the home
        // strip ever sees the touch.
        FMSwizzle(UIViewController.class, @selector(preferredScreenEdgesDeferringSystemGestures), @selector(fm_preferredScreenEdgesDeferringSystemGestures));
        FMSwizzle(UIViewController.class, @selector(childForScreenEdgesDeferringSystemGestures), @selector(fm_childForScreenEdgesDeferringSystemGestures));
        FMSwizzle(UIViewController.class, @selector(prefersHomeIndicatorAutoHidden), @selector(fm_prefersHomeIndicatorAutoHidden));
        FMSwizzle(UIViewController.class, @selector(childForHomeIndicatorAutoHidden), @selector(fm_childForHomeIndicatorAutoHidden));
        
        FMSwizzle(UIWindow.class, @selector(layoutSubviews), @selector(fm_layoutSubviews));
        
        FMSwizzle(UIApplication.class, @selector(setDelegate:), @selector(fm_setDelegate:));
        FMSwizzle(UIApplication.class, @selector(supportedInterfaceOrientationsForWindow:), @selector(fm_supportedInterfaceOrientationsForWindow:));
        FMSwizzle(UIApplication.class, @selector(setIdleTimerDisabled:), @selector(fm_setIdleTimerDisabled:));
        if(UIApplication.sharedApplication.delegate) {
            FMHookAppDelegate(UIApplication.sharedApplication.delegate);
        }
        
        [NSNotificationCenter.defaultCenter addObserverForName:UIDeviceOrientationDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification * _Nonnull note) {
            FMEnsureWindowOrientationLayout();
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.15 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                FMEnsureWindowOrientationLayout();
            });
        }];
        [NSNotificationCenter.defaultCenter addObserverForName:UIWindowDidBecomeVisibleNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification * _Nonnull note) {
            FMEnsureWindowOrientationLayout();
        }];
    });
}

@interface FMHitButton : UIButton
@property(nonatomic,assign) BOOL hitExtendsRight; // ball on left edge
@end
@implementation FMHitButton
- (BOOL)pointInside:(CGPoint)p withEvent:(UIEvent *)event {
    // Generous symmetric hit area (user: taps often missed and
    // needed several tries). The previous +8/+16 asymmetric area
    // extended only toward the screen centre, so taps on the
    // outer half of the visible dot -- and edge taps while the
    // bounce scale is <1 -- fell outside. Min 68x68 centred on
    // the ball: ~8pt past the visible dot on every side at the
    // default 52pt size.
    CGFloat width=MAX(68.,CGRectGetWidth(self.bounds)+20.);
    CGFloat height=MAX(68.,CGRectGetHeight(self.bounds)+24.);
    CGRect hit=CGRectMake((CGRectGetWidth(self.bounds)-width)*.5,
                          (CGRectGetHeight(self.bounds)-height)*.5,
                          width,height);
    return CGRectContainsPoint(hit,p);
}
@end

// Apple-native home-indicator strip: an invisible bottom band in the
// orb overlay (above the guest's remote surface, which swallows
// gestures attached to host/guest windows -- the edge-back lesson),
// with the visible rounded bar centred in it. The strip only
// intercepts touches while the manager says the native gesture is
// live (guest foreground / card page); everywhere else -- host
// desktop included -- touches pass straight through, so desktop
// paging and bottom content are untouched.
@interface FMHomeStripView : UIView
@property(nonatomic,copy) BOOL (^activeCheck)(void);
@property(nonatomic,strong) UIView *bar;
@end
@implementation FMHomeStripView
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    // No alpha gate: if visibility sync ever misses a transition the
    // bar may be stale-hidden, and the swipe must still land (pan
    // began re-shows it). activeCheck alone decides interception.
    if(self.hidden || !self.userInteractionEnabled) return nil;
    if(!CGRectContainsPoint(self.bounds,point)) return nil;
    if(self.activeCheck && !self.activeCheck()) return nil;
    return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat w=self.bounds.size.width>500?180:134;
    // Bar sits 8pt above the screen bottom, iOS home-indicator style.
    self.bar.frame=CGRectMake((self.bounds.size.width-w)*.5,
                              self.bounds.size.height-13,w,5);
    self.bar.layer.cornerRadius=2.5;
}
@end

// Side-pull back strips: invisible 28pt bands on both screen edges
// in the same overlay (above the guest remote surface), with the
// dark arc + chevron indicator from the user's screenshot. Only
// intercept while a guest is foreground; desktop paging untouched.
@interface FMEdgeStripView : UIView
@property(nonatomic,copy) BOOL (^activeCheck)(void);
@end
@implementation FMEdgeStripView
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    if(self.hidden || !self.userInteractionEnabled) return nil;
    if(!CGRectContainsPoint(self.bounds,point)) return nil;
    if(self.activeCheck && !self.activeCheck()) return nil;
    return self;
}
@end
@interface FMEdgeArcView : UIView
@property(nonatomic,assign) BOOL leftSide;
@property(nonatomic,strong) UILabel *chevron;
@end
@implementation FMEdgeArcView
- (instancetype)init {
    if((self=[super init])) {
        self.backgroundColor=UIColor.clearColor;
        self.userInteractionEnabled=NO;
        self.alpha=0;
        _chevron=[UILabel new];
        _chevron.textColor=UIColor.whiteColor;
        _chevron.font=[UIFont systemFontOfSize:26 weight:UIFontWeightSemibold];
        _chevron.textAlignment=NSTextAlignmentCenter;
        [self addSubview:_chevron];
    }
    return self;
}
- (void)setLeftSide:(BOOL)leftSide {
    _leftSide=leftSide;
    self.chevron.text=leftSide?@"\u2039":@"\u203a";
    [self setNeedsDisplay];
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat w=self.bounds.size.width,h=self.bounds.size.height;
    self.chevron.frame=CGRectMake(self.leftSide?w*.18:w*.42,h*.5-22,w*.4,44);
}
- (void)drawRect:(CGRect)rect {
    CGFloat w=rect.size.width,h=rect.size.height;
    UIBezierPath *path=[UIBezierPath bezierPath];
    if(self.leftSide) {
        [path moveToPoint:CGPointMake(0,0)];
        [path addQuadCurveToPoint:CGPointMake(w,h*.5)
                     controlPoint:CGPointMake(w*.92,h*.26)];
        [path addQuadCurveToPoint:CGPointMake(0,h)
                     controlPoint:CGPointMake(w*.92,h*.74)];
    } else {
        [path moveToPoint:CGPointMake(w,0)];
        [path addQuadCurveToPoint:CGPointMake(0,h*.5)
                     controlPoint:CGPointMake(w*.08,h*.26)];
        [path addQuadCurveToPoint:CGPointMake(w,h)
                     controlPoint:CGPointMake(w*.08,h*.74)];
    }
    [path closePath];
    [[UIColor colorWithWhite:0 alpha:.58] setFill];
    [path fill];
}
@end

@interface FMManager : NSObject
@property(nonatomic,strong) UIWindow *window;
@property(nonatomic,strong) UIView *overlayView;
@property(nonatomic,strong) LCOrbitContext *orbitContext;
@property(nonatomic,strong) UIButton *orb;
@property(nonatomic,strong) FMHomeStripView *homeStrip;
@property(nonatomic,strong) FMEdgeStripView *edgeStripL;
@property(nonatomic,strong) FMEdgeStripView *edgeStripR;
@property(nonatomic,strong) FMEdgeArcView *edgeArcL;
@property(nonatomic,strong) FMEdgeArcView *edgeArcR;
@property(nonatomic,assign) NSUInteger homeDwellGeneration;
@property(nonatomic,strong) UIView *orbSettingsPanel;
@property(nonatomic,strong) UIButton *orbSettingsCatcher;
@property(nonatomic,strong) UILabel *orbSizeValueLabel;
@property(nonatomic,strong) UILabel *orbFlashValueLabel;
@property(nonatomic,strong) UILabel *orbFadeValueLabel;
@property(nonatomic,assign) CGFloat orbSize;
@property(nonatomic,assign) NSInteger orbColorIndex;
@property(nonatomic,assign) CGFloat orbFlashInterval;
@property(nonatomic,assign) CGFloat orbFadeDelay;
@property(nonatomic,assign) BOOL orbLongPressSettingsEnabled;
@property(nonatomic,strong) id orbLongSettingsObserver;
@property(nonatomic,assign) CGFloat orbY;
@property(nonatomic,assign) CGFloat orbYLandscape;
@property(nonatomic,assign) BOOL left;
@property(nonatomic,assign) BOOL isPanning;
@property(nonatomic,assign) BOOL orbFaded;
@property(nonatomic,assign) BOOL orbWasLandscape;
@property(nonatomic,assign) BOOL panSuppressed;
@property(nonatomic,assign) NSUInteger fadeGeneration;
@property(nonatomic,assign) NSTimeInterval orbWakeGraceUntil;
@property(nonatomic,assign) BOOL orbWakeWasLandscape;
@property(nonatomic,assign) NSUInteger layoutGeneration;
@property(nonatomic,assign) NSUInteger flashResumeGeneration;
@property(nonatomic,strong) id layoutObserver;
@property(nonatomic,strong) id orientationObserver;
@property(nonatomic,strong) id taskSwitcherPresentObserver;
@property(nonatomic,strong) id taskSwitcherDismissObserver;
@property(nonatomic,assign) BOOL orbHiddenOnHostPage;
@property(nonatomic,strong) id orbHostPageObserver;
+ (instancetype)shared;
- (void)installIfPossible;
- (void)detachFromScene;
- (void)scheduleOrbFade;
- (void)fadeOrbNow;
- (void)wakeOrb;
- (void)ensureOrbFlash;
- (void)restartOrbFlash;
- (void)stopOrbFlash;
- (BOOL)taskSwitcherIsPresenting;
- (BOOL)orbIsLandscape;
- (void)noteOrbOrientation;
- (void)showMessage:(NSString *)title details:(NSString *)detail;
- (void)fm_dotDoubleTap;
- (BOOL)guestIsForeground;
- (void)compactReturnHome;
- (void)fm_dotTouchDown;
- (void)fm_dotTouchUpInside;
- (void)fm_dotTouchCancelled;
- (void)fm_dotLongPress:(UILongPressGestureRecognizer *)gesture;
- (void)fm_attemptPresentCards:(NSUInteger)generation attempt:(NSUInteger)attempt;
- (BOOL)fm_homeGestureActive;
- (void)fm_ensureHomeStrip;
- (void)fm_refreshHomeStrip;
- (void)fm_applyOrbVisibility;
- (void)fm_homePan:(UIPanGestureRecognizer *)gesture;
- (BOOL)fm_edgeGestureActive;
- (void)fm_ensureEdgeStrips;
- (void)fm_edgePan:(UIPanGestureRecognizer *)gesture;
- (void)fm_edgeBackAction;
- (void)drawOrb;
@end

static NSTimeInterval FMDotLastTapTime=0;
static NSUInteger FMDotTapGeneration=0;
static BOOL FMDotSuppressTap=NO;
static BOOL FMDotWakeTouch=NO;
// Second press went DOWN inside the double-tap window: the release
// counts as a double tap even if the finger lifts after the window
// (was: release had to land inside it too, so a slightly slow lift
// turned the double into a delayed single -- felt unresponsive).
static BOOL FMDotPendingDouble=NO;
static NSTimeInterval FMDotPendingDoubleDownTime=0;
// Bounded double-tap card-presentation retry generation: a newer
// double tap supersedes, a single tap / drag / long press cancels.
static NSUInteger FMDotDoubleTapGeneration=0;
@implementation FMManager {
    CGPoint _panOriginalCenter;
    __weak UIButton *_panOrb;
    NSTimeInterval _panStartTime;
    CGFloat _panMaxTranslation;
    NSInteger _homeMode; // 0 undecided, 1 vertical, 2 horizontal
    BOOL _homeTriggered;
    BOOL _homeCrossedHome;
    CGPoint _homeLastTranslation;
    BOOL _edgeLeft;
    BOOL _edgeDead;
    BOOL _edgeCrossed;
}
+ (instancetype)shared {
    static FMManager *m; static dispatch_once_t once;
    dispatch_once(&once,^{m=[FMManager new];});
    return m;
}
- (UIWindowScene *)foregroundScene {
    for(UIScene *s in UIApplication.sharedApplication.connectedScenes) {
        if([s isKindOfClass:UIWindowScene.class] &&
           s.activationState==UISceneActivationStateForegroundActive)
            return (UIWindowScene*)s;
    }
    return nil;
}

- (void)installIfPossible {
    UIWindowScene *scene=[self foregroundScene];
    if(!scene || (![LCOrbitHost guestInfo] && !FMHostUI())) return;
    CGRect sceneBounds=scene.coordinateSpace.bounds;
    if(!isfinite(sceneBounds.size.width) || !isfinite(sceneBounds.size.height) ||
       sceneBounds.size.width<=0 || sceneBounds.size.height<=0) return;
    SEL sideSel=NSSelectorFromString(@"isSideStore");
    SEL procSel=NSSelectorFromString(@"isLiveProcess");
    if(![NSUserDefaults respondsToSelector:sideSel] || ![NSUserDefaults respondsToSelector:procSel]) return;
    if(((BOOL(*)(id,SEL))objc_msgSend)(NSUserDefaults.class,sideSel) ||
       ((BOOL(*)(id,SEL))objc_msgSend)(NSUserDefaults.class,procSel)) return;
    if(self.window && self.window.windowScene != scene) [self detachFromScene];
    if(self.window) {
        // Self-heal on every lifecycle pass: first entry can mount the
        // overlay before the host window finished layout (stale frame /
        // safe area), leaving host UI covered or taps dead until the
        // user re-enters. Always re-sync frame, orb and key window.
        [self.orbitContext.overlays updateFrame];
        if(self.window.hidden) self.window.hidden=NO;
        if(self.overlayView.hidden) self.overlayView.hidden=NO;
        if(self.overlayView.alpha<1) self.overlayView.alpha=1;
        if(!self.orb || self.orb.superview!=self.overlayView) [self drawOrb];
        else {
            // Never move the orb under a finger that is mid-tap:
            // a frame reset between touch down/up turns the tap
            // into TouchUpOutside and the click is lost.
            if(!self.isPanning && !self.orb.isTracking) self.orb.frame=[self orbFrame];
            // Returning from background / guest: system may have
            // stripped the flash animations while off screen.
            [self ensureOrbFlash];
        }
        // The ball is the only gesture surface; nothing may leave it
        // hidden or non-interactive across a lifecycle pass.
        [self fm_applyOrbVisibility];
        if(!self.orb.userInteractionEnabled) self.orb.userInteractionEnabled=YES;
        if(self.window.isKeyWindow) {
            for(UIWindow *candidate in scene.windows)
                if(candidate!=self.window && candidate.windowLevel==UIWindowLevelNormal && !candidate.hidden) {
                    [candidate makeKeyWindow];
                    break;
                }
        }
        [self noteOrbOrientation];
        [self fm_applyOrbVisibility];
        [self fm_refreshHomeStrip];
            return;
    }
    self.overlayView=[self.orbitContext.overlays mountModule:@"FloatingMenu" inScene:scene];
    if(!self.overlayView) return;
    self.window=self.orbitContext.overlays.window;
    self.orbSize=Clamp(FloatPref(@"orbSize",52),40,72);
    self.orbColorIndex=MAX(0,MIN(6,(NSInteger)FloatPref(@"orbColorIndex",0)));
    self.orbFlashInterval=Clamp(FloatPref(@"orbFlashInterval",.55),.20,2.0);
    self.orbFadeDelay=Clamp(FloatPref(@"orbFadeDelay",10),3,60);
    self.orbY=Clamp(FloatPref(@"orbY",.50),.10,.90);
    self.orbYLandscape=Clamp(FloatPref(@"orbYLandscape",self.orbY),.15,.85);
    self.left=BoolPref(@"onLeft",NO);
    self.orbLongPressSettingsEnabled=BoolPref(@"orbLongPressSettingsEnabled",YES);
    if(!self.orbLongSettingsObserver) {
        __weak typeof(self) weakSelf=self;
        self.orbLongSettingsObserver=[NSNotificationCenter.defaultCenter addObserverForName:@"LCOrbLongPressSettingsNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            id on=note.userInfo[@"on"];
            if(!on) return;
            weakSelf.orbLongPressSettingsEnabled=[on boolValue];
            SetPref(@"orbLongPressSettingsEnabled",@([on boolValue]));
            if(![on boolValue]) [weakSelf hideOrbSettingsPanel];
        }];
    }
    if(!self.orbHostPageObserver) {
        __weak typeof(self) weakSelf=self;
        self.orbHostPageObserver=[NSNotificationCenter.defaultCenter addObserverForName:@"LCOrbHostPageNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            id onApp=note.userInfo[@"onApp"];
            if(!onApp) return;
            weakSelf.orbHiddenOnHostPage=![onApp boolValue];
            [weakSelf fm_applyOrbVisibility];
        }];
    }
    if(!self.orientationObserver) {
        __weak typeof(self) weakSelf=self;
        self.orientationObserver=[NSNotificationCenter.defaultCenter addObserverForName:UIDeviceOrientationDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            [weakSelf refreshLayout];
        }];
    }
    static dispatch_once_t flashResumeOnce;
    dispatch_once(&flashResumeOnce, ^{
        // Exit host/guest and re-enter: layer animations are removed
        // while backgrounded, and lifecycle install passes can run
        // before the scene is fully active (re-added animations get
        // stripped again). Re-check shortly after becoming active.
        for(NSString *name in @[UIApplicationDidBecomeActiveNotification,
                                UIApplicationWillEnterForegroundNotification,
                                UISceneDidActivateNotification]) {
            [NSNotificationCenter.defaultCenter addObserverForName:name object:nil
                queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
                FMManager *manager=[FMManager shared];
                [manager ensureOrbFlash];
                // Become-active + foreground + scene-activate fire
                // together; coalesce their delayed restarts into one
                // instead of resetting the flash phase three times.
                NSUInteger generation=++manager.flashResumeGeneration;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.35*NSEC_PER_SEC)),
                               dispatch_get_main_queue(),^{
                    if(generation==manager.flashResumeGeneration)
                        [manager restartOrbFlash];
                });
            }];
        }
    });
    if(!self.layoutObserver) {
        __weak typeof(self) weakSelf=self;
        self.layoutObserver=[NSNotificationCenter.defaultCenter addObserverForName:@"LCOrbitOverlayLayoutDidChangeNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            [weakSelf refreshLayout];
        }];
    }
    if(!self.taskSwitcherPresentObserver) {
        __weak typeof(self) weakSelf=self;
        // Multitask card page: never fade. Entering wakes the ball and
        // cancels any pending fade; leaving restarts the 10s idle timer
        // (landscape still fades immediately outside the card page).
        self.taskSwitcherPresentObserver=[NSNotificationCenter.defaultCenter addObserverForName:@"LCOrbitTaskSwitcherDidPresentNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            weakSelf.fadeGeneration++;
            weakSelf.orbFaded=NO;
            if(weakSelf.orb) [UIView animateWithDuration:.12 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0 options:UIViewAnimationOptionBeginFromCurrentState animations:^{weakSelf.orb.alpha=1;} completion:nil];
            [weakSelf restartOrbFlash];
            [weakSelf fm_refreshHomeStrip];
        }];
        self.taskSwitcherDismissObserver=[NSNotificationCenter.defaultCenter addObserverForName:@"LCOrbitTaskSwitcherDidDismissNotification" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){
            if([weakSelf orbIsLandscape]) [weakSelf fadeOrbNow];
            else [weakSelf scheduleOrbFade];
            // Dismiss lands on a guest or the desktop; re-sync the
            // home bar once the transition has settled.
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.45*NSEC_PER_SEC)),
                           dispatch_get_main_queue(),^{[weakSelf fm_refreshHomeStrip];});
        }];
    }
    [self drawOrb];
    [self fm_refreshHomeStrip];
}
- (BOOL)orbIsLandscape {
    // Scene orientation is authoritative. Window bounds can keep
    // the pre-rotation swapped size, which made this flip back and
    // forth during layout bursts: each false portrait->landscape
    // edge re-faded the ball immediately, so a wake tap in
    // landscape (or back in portrait) looked completely dead.
    UIInterfaceOrientation orient=self.window.windowScene.interfaceOrientation;
    if(orient==UIInterfaceOrientationLandscapeLeft ||
       orient==UIInterfaceOrientationLandscapeRight) return YES;
    if(orient==UIInterfaceOrientationPortrait ||
       orient==UIInterfaceOrientationPortraitUpsideDown) return NO;
    return self.window && self.window.bounds.size.width>self.window.bounds.size.height+1.0;
}
- (void)noteOrbOrientation {
    BOOL landscape=[self orbIsLandscape];
    if(landscape && !self.orbWasLandscape) [self fadeOrbNow];
    else if(!landscape && self.orbWasLandscape && self.orbFaded &&
            ![self taskSwitcherIsPresenting]) {
        // Leaving landscape: the forced landscape fade ends here.
        // Wake and restart the normal idle timer instead of
        // staying dimmed (and apparently dead) in portrait.
        [self wakeOrb];
    }
    self.orbWasLandscape=landscape;
}
- (BOOL)taskSwitcherIsPresenting {
    return [LCOrbitTaskSwitcher isPresenting];
}
- (void)fadeOrbNow {
    if(self.orbSettingsPanel) return; // panel open: never dim under it
    if(self.isPanning) {
        // Fading mid-drag set orbFaded without dimming (alpha anim
        // skipped while panning): next tap was eaten as a wake tap.
        [self scheduleOrbFade];
        return;
    }
    if([self taskSwitcherIsPresenting]) {
        // Card page never fades, even in landscape.
        self.fadeGeneration++;
        self.orbFaded=NO;
        if(self.orb) self.orb.alpha=1;
        return;
    }
    // Detached/stopped: a late dismiss notification must not set
    // orbFaded with no ball on screen -- the next install would
    // draw dimmed/stopped and eat the first tap as a wake tap.
    if(!self.window) return;
    // Wake grace: a wake tap earns the full idle delay even in
    // landscape. Rotation/layout bursts used to re-trigger the
    // landscape immediate fade right after the tap, so the ball
    // never visibly recovered. Defer to the end of the grace.
    NSTimeInterval remaining=self.orbWakeGraceUntil-[NSDate timeIntervalSinceReferenceDate];
    if(remaining>0.05 && [self orbIsLandscape]==self.orbWakeWasLandscape) {
        NSUInteger generation=++self.fadeGeneration;
        __weak typeof(self) weakSelf=self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(remaining*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
            if(generation!=weakSelf.fadeGeneration || weakSelf.isPanning) return;
            [weakSelf fadeOrbNow];
        });
        return;
    }
    self.fadeGeneration++;
    self.orbFaded=YES;
    [self stopOrbFlash];
    if(self.orb && !self.isPanning)
        [UIView animateWithDuration:.3 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0 options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction animations:^{self.orb.alpha=.35;} completion:nil];
}
- (void)wakeOrb {
    self.orbFaded=NO;
    NSTimeInterval delay=self.orbFadeDelay>0?Clamp(self.orbFadeDelay,3,60):10;
    self.orbWakeGraceUntil=[NSDate timeIntervalSinceReferenceDate]+delay;
    self.orbWakeWasLandscape=[self orbIsLandscape];
    // Instant wake: no fade-in wait, full opacity + flash at once.
    // Drop any in-flight fade animation first or the presentation
    // layer keeps dimming then snaps back.
    if(self.orb) { [self.orb.layer removeAnimationForKey:@"opacity"];
        [UIView performWithoutAnimation:^{self.orb.alpha=1;}]; }
    // After the 10s fade the flash must come back with the wake tap,
    // not stay stopped/dimmed until a redraw. Force a restart: the
    // animation objects can still exist but no longer be running.
    [self restartOrbFlash];
    [self scheduleOrbFade];
}
- (void)scheduleOrbFade {
    // AssistiveTouch behavior: idle 10s -> dim; the first tap after that
    // only wakes the ball, the next tap works normally. On the multitask
    // card page the ball never fades and no timer runs.
    if([self taskSwitcherIsPresenting]) {
        self.fadeGeneration++;
        self.orbFaded=NO;
        if(self.orb) self.orb.alpha=1;
        return;
    }
    if(!self.window) return; // detached: nothing to fade
    NSUInteger generation=++self.fadeGeneration;
    NSTimeInterval delay=self.orbFadeDelay>0?Clamp(self.orbFadeDelay,3,60):10;
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(delay*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(generation!=weakSelf.fadeGeneration || weakSelf.isPanning) return;
        [weakSelf fadeOrbNow];
    });
}
- (void)refreshLayout {
    if(!self.window) return;
    // Even mid-pan the overlay frame/orientation must re-sync: a
    // pan interrupted by rotation left isPanning stuck and every
    // later layout pass returned early, freezing the ball at a
    // stale position with dead taps. Only the orb move is skipped
    // while a finger is actually tracking it.
    [self.orbitContext.overlays updateFrame];
    if(self.orbSettingsPanel &&
       !CGRectContainsRect(self.window.bounds,self.orbSettingsPanel.frame))
        [self hideOrbSettingsPanel];
    if(self.orb && !self.isPanning && !self.orb.isTracking) self.orb.frame=[self orbFrame];
    // Self-heal interaction state across rotation.
    if(self.orb) {
        [self fm_applyOrbVisibility];
        if(!self.orb.userInteractionEnabled) self.orb.userInteractionEnabled=YES;
    }
    // Landscape: fade immediately on entering it (wake tap still works,
    // with the usual idle grace before fading again; never on card page).
    [self noteOrbOrientation];
    [self fm_refreshHomeStrip];
    // Orientation/layout notifications arrive in bursts; only the
    // last delayed re-sync needs to run.
    NSUInteger generation=++self.layoutGeneration;
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.35*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(generation!=weakSelf.layoutGeneration) return;
        if(!weakSelf.window) return;
        [weakSelf.orbitContext.overlays updateFrame];
        if(weakSelf.orb && !weakSelf.isPanning && !weakSelf.orb.isTracking)
            weakSelf.orb.frame=[weakSelf orbFrame];
        [weakSelf noteOrbOrientation];
        [weakSelf fm_refreshHomeStrip];
    });
}
- (void)detachFromScene {
    // Reset transient gesture/fade state: a pan interrupted by
    // scene detach left isPanning=YES and drawOrb refused forever.
    self.isPanning=NO; self.panSuppressed=NO; self.orbFaded=NO;
    self.orbWasLandscape=NO; self.orbWakeGraceUntil=0;
    self.fadeGeneration++; FMDotSuppressTap=NO; FMDotWakeTouch=NO; FMDotPendingDouble=NO;
    FMDotLastTapTime=0; FMDotTapGeneration++;
    self.homeDwellGeneration++; _homeMode=0; _homeTriggered=NO;
    FMUpdateSystemGestureDeferral(NO);
    [self.orbitContext.overlays unmountModule:@"FloatingMenu"];
    self.orb=nil; self.homeStrip=nil; self.edgeStripL=nil; self.edgeStripR=nil; self.edgeArcL=nil; self.edgeArcR=nil; self.orbSettingsPanel=nil; self.orbSettingsCatcher=nil; self.orbSizeValueLabel=nil; self.orbFlashValueLabel=nil; self.orbFadeValueLabel=nil;
    self.overlayView=nil; self.window=nil;
}
- (CGRect)orbFrame {
    // Authoritative size from scene orientation + screen sides, so
    // the ball is never placed by stale swapped window bounds
    // (drawn on screen but outside the tappable layer, or off the
    // visible edge entirely after rotating back to portrait).
    CGSize screenSize=UIScreen.mainScreen.bounds.size;
    CGFloat shortSide=MIN(screenSize.width,screenSize.height);
    CGFloat longSide=MAX(screenSize.width,screenSize.height);
    BOOL landscape=[self orbIsLandscape];
    CGRect b=landscape?CGRectMake(0,0,longSide,shortSide)
                      :CGRectMake(0,0,shortSide,longSide);
    if(shortSide<=0 || longSide<=0) b=self.window.bounds;
    UIEdgeInsets safe=self.window.safeAreaInsets;
    CGFloat size=self.orbSize>0?Clamp(self.orbSize,40,72):52;
    CGFloat w=size,h=size;
    CGFloat x=self.left ? 4.0 : (b.size.width - w - 4.0);
    CGFloat top=MAX(landscape ? 14.0 : 25.0, safe.top + 6.0);
    CGFloat bottom=MAX(landscape ? 16.0 : 24.0, safe.bottom + 8.0);
    CGFloat latest=b.size.height-h-bottom;
    CGFloat ratio=landscape ? Clamp(self.orbYLandscape,.15,.85) : Clamp(self.orbY,.10,.90);
    CGFloat y=latest<top?MAX(0,(b.size.height-h)*.5):Clamp(b.size.height*ratio-h*.5,top,latest);
    if(landscape) {
        UIInterfaceOrientation io=self.window.windowScene.interfaceOrientation;
        BOOL notchOnThisSide = (self.left && io == UIInterfaceOrientationLandscapeRight && safe.left > 24.0)
                            || (!self.left && io == UIInterfaceOrientationLandscapeLeft && safe.right > 24.0);
        if(notchOnThisSide && latest > top) {
            CGFloat mid=b.size.height*0.5, islandHalf=74.0, orbMid=y+h*0.5;
            if(fabs(orbMid-mid) < islandHalf+h*0.5) {
                CGFloat aboveY=mid-islandHalf-h-6.0, belowY=mid+islandHalf+6.0;
                if(orbMid<mid && aboveY>=top) y=aboveY;
                else if(belowY<=latest) y=belowY;
                else if(aboveY>=top) y=aboveY;
            }
        }
    }
    return CGRectMake(x,y,w,h);
}
- (UIColor *)orbCoreColor {
    switch(MAX(0,MIN(6,self.orbColorIndex))) {
        case 1: return [UIColor colorWithRed:.08 green:.08 blue:.10 alpha:.96];
        case 2: return [UIColor colorWithRed:.10 green:.48 blue:1.0 alpha:.96];
        case 3: return [UIColor colorWithRed:.16 green:.78 blue:.42 alpha:.96];
        case 4: return [UIColor colorWithRed:1.0 green:.52 blue:.12 alpha:.96];
        case 5: return [UIColor colorWithRed:1.0 green:.32 blue:.58 alpha:.96];
        case 6: return [UIColor colorWithRed:.58 green:.34 blue:1.0 alpha:.96];
        default: return [UIColor.whiteColor colorWithAlphaComponent:.95];
    }
}

- (void)startOrbDynamicFlash:(UIView *)core ring:(UIView *)ring {
    // Colour rendering is always on: dynamic flashing at the user interval.
    [core.layer removeAnimationForKey:@"orbDynamicFlashColor"];
    [core.layer removeAnimationForKey:@"orbDynamicFlashScale"];
    [ring.layer removeAnimationForKey:@"orbDynamicFlashRing"];
    core.backgroundColor=[self orbCoreColor];
    ring.alpha=1;
    // Dynamic flashing: the selected core colour continuously pulses
    // brighter/dimmer and gently scales, with the ring breathing in
    // sync. Layer animations keep running across fade/wake (alpha is
    // on the button, not the core) and restart on every redraw.
    NSTimeInterval interval=Clamp(self.orbFlashInterval>0?self.orbFlashInterval:.55,.20,2.0);
    UIColor *base=[self orbCoreColor];
    CGFloat h=0,sat=0,bri=0,alp=0;
    UIColor *bright=base;
    if([base getHue:&h saturation:&sat brightness:&bri alpha:&alp]) {
        bright=[UIColor colorWithHue:fmod(h+0.08,1.0)
                          saturation:MAX(0.15,sat*0.55)
                          brightness:MIN(1.0,bri+0.35) alpha:1.0];
    } else {
        bright=UIColor.whiteColor;
    }
    CABasicAnimation *colorAnim=[CABasicAnimation animationWithKeyPath:@"backgroundColor"];
    colorAnim.fromValue=(id)base.CGColor;
    colorAnim.toValue=(id)bright.CGColor;
    colorAnim.duration=interval;
    colorAnim.autoreverses=YES;
    colorAnim.repeatCount=HUGE_VALF;
    colorAnim.timingFunction=[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    if(@available(iOS 15.0,*)) colorAnim.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    [core.layer addAnimation:colorAnim forKey:@"orbDynamicFlashColor"];
    CABasicAnimation *scaleAnim=[CABasicAnimation animationWithKeyPath:@"transform.scale"];
    scaleAnim.fromValue=@0.94;
    scaleAnim.toValue=@1.08;
    scaleAnim.duration=interval;
    scaleAnim.autoreverses=YES;
    scaleAnim.repeatCount=HUGE_VALF;
    scaleAnim.timingFunction=[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    if(@available(iOS 15.0,*)) scaleAnim.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    [core.layer addAnimation:scaleAnim forKey:@"orbDynamicFlashScale"];
    CABasicAnimation *ringAnim=[CABasicAnimation animationWithKeyPath:@"opacity"];
    ringAnim.fromValue=@0.45;
    ringAnim.toValue=@1.0;
    ringAnim.duration=interval;
    ringAnim.autoreverses=YES;
    ringAnim.repeatCount=HUGE_VALF;
    ringAnim.timingFunction=[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseInEaseOut];
    if(@available(iOS 15.0,*)) ringAnim.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    [ring.layer addAnimation:ringAnim forKey:@"orbDynamicFlashRing"];
}
- (void)stopOrbFlash {
    // Faded state: flashing stops completely; the wake tap restarts
    // it (restartOrbFlash in wakeOrb). Reset to the plain core look.
    if(!self.orb) return;
    UIView *core=[self.orb viewWithTag:9203];
    UIView *ring=[self.orb viewWithTag:9202];
    [core.layer removeAnimationForKey:@"orbDynamicFlashColor"];
    [core.layer removeAnimationForKey:@"orbDynamicFlashScale"];
    [ring.layer removeAnimationForKey:@"orbDynamicFlashRing"];
    if(core) core.backgroundColor=[self orbCoreColor];
    if(ring) ring.alpha=1;
}
- (void)restartOrbFlash {
    // Faded ball stays stopped until the wake tap enables it again.
    if(!self.orb || (self.orbFaded && ![self taskSwitcherIsPresenting])) return;
    UIView *core=[self.orb viewWithTag:9203];
    UIView *ring=[self.orb viewWithTag:9202];
    if(core && ring) [self startOrbDynamicFlash:core ring:ring];
}
- (void)ensureOrbFlash {
    // iOS strips layer animations when the app backgrounds / the
    // overlay window leaves the screen (exit guest, exit host), and
    // nothing re-added them on return: the ball stayed but stopped
    // flashing until a redraw (size/colour change). Restart only
    // when an animation is actually missing, so a running flash is
    // never reset by lifecycle/layout passes.
    if(!self.orb || (self.orbFaded && ![self taskSwitcherIsPresenting])) return;
    UIView *core=[self.orb viewWithTag:9203];
    UIView *ring=[self.orb viewWithTag:9202];
    if(!core || !ring) return;
    if([core.layer animationForKey:@"orbDynamicFlashColor"] &&
       [core.layer animationForKey:@"orbDynamicFlashScale"] &&
       [ring.layer animationForKey:@"orbDynamicFlashRing"]) return;
    [self startOrbDynamicFlash:core ring:ring];
}
- (void)animateOrbTap:(BOOL)isDouble {
    if(!self.orb) return;
    UIView *orb=self.orb;
    // Start from the scale currently on screen so a double tap that
    // interrupts the single-tap bounce does not snap back to 1.0.
    CALayer *presentation=orb.layer.presentationLayer;
    CGFloat current=presentation?sqrt(presentation.affineTransform.a*presentation.affineTransform.a+
                                      presentation.affineTransform.c*presentation.affineTransform.c):1.0;
    if(!(current>0.5&&current<1.6)) current=1.0;
    [orb.layer removeAnimationForKey:@"orbTapBounce"];
    CAKeyframeAnimation *bounce=[CAKeyframeAnimation animationWithKeyPath:@"transform.scale"];
    if(isDouble) {
        // Double tap: bigger pop with a small overshoot.
        bounce.values=@[@(current),@0.86,@1.16,@0.97,@1.0];
        bounce.keyTimes=@[@0,@0.22,@0.52,@0.78,@1.0];
        bounce.duration=.30;
    } else {
        // Single tap: quick press-in and spring back.
        bounce.values=@[@(current),@0.88,@1.06,@1.0];
        bounce.keyTimes=@[@0,@0.30,@0.65,@1.0];
        bounce.duration=.28;
    }
    // Per-segment ease-out: a single timingFunction leaves the
    // keyframe segments near-linear, which reads stiff vs springs.
    {
        CAMediaTimingFunction *easeOut=[CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        NSMutableArray *fns=[NSMutableArray array];
        for(NSUInteger i=1;i<bounce.values.count;i++) [fns addObject:easeOut];
        bounce.timingFunctions=fns;
    }
    if(@available(iOS 15.0,*)) bounce.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    [orb.layer addAnimation:bounce forKey:@"orbTapBounce"];
}
- (void)fm_orbSettingsOutsideTapped {
    // Tap anywhere outside the settings panel closes it. The
    // full-screen catcher consumes that tap, so the app underneath
    // is not also activated by the dismissing touch.
    [self hideOrbSettingsPanel];
}
- (void)hideOrbSettingsPanel {
    if(!self.orbSettingsPanel) return;
    UIView *panel=self.orbSettingsPanel;
    [self.orbSettingsCatcher removeFromSuperview];
    self.orbSettingsCatcher=nil;
    self.orbSettingsPanel=nil; self.orbSizeValueLabel=nil; self.orbFlashValueLabel=nil; self.orbFadeValueLabel=nil;
    [UIView animateWithDuration:.18 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{panel.alpha=0;panel.transform=CGAffineTransformMakeScale(.96,.96);}
        completion:^(BOOL finished){ [panel removeFromSuperview]; }];
    [self wakeOrb]; // undo any fade that landed while panel was open
    // wakeOrb already schedules the idle fade; scheduling again
    // only queued a second dispatch_after for generation to kill.
}
- (void)fm_orbSizeChanged:(UISlider *)slider {
    CGFloat size=Clamp(round(slider.value),40,72);
    slider.value=size;
    if(size==self.orbSize && self.orb) return; // same step: no redraw/write
    self.orbSize=size;
    self.orbSizeValueLabel.text=[NSString stringWithFormat:@"%.0f",self.orbSize];
    SetPrefDebounced(@"orbSize",@(self.orbSize));
    // Redraw at the new size but keep the settings panel on top.
    UIView *panel=self.orbSettingsPanel;
    [self drawOrb];
    if(panel) [self.overlayView bringSubviewToFront:panel];
}
- (NSArray<UIView *> *)allSubviewsOf:(UIView *)view {
    NSMutableArray<UIView *> *out=[NSMutableArray array];
    for(UIView *sub in view.subviews) {
        [out addObject:sub];
        [out addObjectsFromArray:[self allSubviewsOf:sub]];
    }
    return out;
}
- (void)fm_pressDown:(UIButton *)sender {
    [UIView animateWithDuration:.12 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{sender.transform=CGAffineTransformMakeScale(.88,.88);} completion:nil];
}
- (void)fm_pressUp:(UIButton *)sender {
    [UIView animateWithDuration:.22 delay:0 usingSpringWithDamping:.85 initialSpringVelocity:.4
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{sender.transform=CGAffineTransformIdentity;} completion:nil];
}
- (void)fm_orbColorTapped:(UIButton *)sender {
    self.orbColorIndex=MAX(0,MIN(6,sender.tag-9300));
    SetPref(@"orbColorIndex",@(self.orbColorIndex));
    UIView *panel=self.orbSettingsPanel;
    [self drawOrb];
    if(panel) {
        [self.overlayView bringSubviewToFront:panel];
        for(UIView *sub in [self allSubviewsOf:panel]) {
            if([sub isKindOfClass:UIButton.class] && sub.tag>=9300 && sub.tag<=9306) {
                sub.layer.borderWidth=(sub.tag-9300==self.orbColorIndex)?2.5:1.0;
                sub.layer.borderColor=[UIColor.labelColor colorWithAlphaComponent:
                    (sub.tag-9300==self.orbColorIndex)?.95:.35].CGColor;
            }
        }
    }
}
- (void)fm_orbFlashIntervalChanged:(UISlider *)slider {
    // Flash interval: 0.20-2.00s in 0.05s steps, applied live.
    NSTimeInterval interval=Clamp(round(slider.value*20.0)/20.0,.20,2.0);
    slider.value=interval;
    if(fabs(interval-self.orbFlashInterval)<0.001 && self.orb) return;
    self.orbFlashInterval=interval;
    self.orbFlashValueLabel.text=[NSString stringWithFormat:@"%.2fs",self.orbFlashInterval];
    SetPrefDebounced(@"orbFlashInterval",@(self.orbFlashInterval));
    // Restart the flash on the existing core/ring instead of
    // rebuilding the whole orb (button + gestures) on every tick.
    UIView *core=[self.orb viewWithTag:9203];
    UIView *ring=[self.orb viewWithTag:9202];
    if(core && ring) [self startOrbDynamicFlash:core ring:ring];
    else {
        UIView *panel=self.orbSettingsPanel;
        [self drawOrb];
        if(panel) [self.overlayView bringSubviewToFront:panel];
    }
}
- (void)fm_orbFadeDelayChanged:(UISlider *)slider {
    // Idle fade delay: 3-60s in 1s steps, applied on next schedule
    // (closing the panel reschedules with the new value).
    CGFloat delay=Clamp(round(slider.value),3,60);
    slider.value=delay;
    if(delay==self.orbFadeDelay) return;
    self.orbFadeDelay=delay;
    self.orbFadeValueLabel.text=[NSString stringWithFormat:@"%.0fs",self.orbFadeDelay];
    SetPrefDebounced(@"orbFadeDelay",@(self.orbFadeDelay));
}
- (void)fm_dotLongPress:(UILongPressGestureRecognizer *)gesture {
    if(gesture.state==UIGestureRecognizerStateEnded ||
       gesture.state==UIGestureRecognizerStateCancelled ||
       gesture.state==UIGestureRecognizerStateFailed) {
        NSUInteger generation=FMDotTapGeneration;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.05*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
            if(generation!=FMDotTapGeneration)return;
            FMDotSuppressTap=NO; FMDotWakeTouch=NO;
        });
        return;
    }
    if(gesture.state!=UIGestureRecognizerStateBegan || !self.window || !self.overlayView) return;
    FMDotSuppressTap=YES; FMDotTapGeneration++; FMDotLastTapTime=0; FMDotPendingDouble=NO;
    FMDotDoubleTapGeneration++; // long press cancels a pending card retry
    self.fadeGeneration++; self.orbFaded=NO;
    if(self.orb) self.orb.alpha=1;
    [self restartOrbFlash];
    if(self.orbSettingsPanel) { [self hideOrbSettingsPanel]; return; }
    if(!self.orbLongPressSettingsEnabled) { // switch off in grid settings
        [self scheduleOrbFade]; // Began cancelled the fade timer above
        return;
    }
    [self showOrbSettingsPanel];
}
- (void)showOrbSettingsPanel {
    if(self.orbSize<=0) self.orbSize=Clamp(FloatPref(@"orbSize",52),40,72);
    self.orbFlashInterval=Clamp(FloatPref(@"orbFlashInterval",.55),.20,2.0);
    self.orbFadeDelay=Clamp(FloatPref(@"orbFadeDelay",10),3,60);
    CGRect b=self.window.bounds;
    CGFloat panelW=232,panelH=260;
    CGRect orb=self.orb?self.orb.frame:[self orbFrame];
    CGFloat x=self.left?CGRectGetMaxX(orb)+10:CGRectGetMinX(orb)-panelW-10;
    x=Clamp(x,12,MAX(12,b.size.width-panelW-12));
    CGFloat y=Clamp(CGRectGetMidY(orb)-panelH*.5,MAX(12,self.window.safeAreaInsets.top+8),
                    MAX(12,b.size.height-panelH-MAX(12,self.window.safeAreaInsets.bottom+8)));
    UIView *panel=[[UIView alloc] initWithFrame:CGRectMake(x,y,panelW,panelH)];
    panel.tag=9299;
    // Frosted, slightly translucent like every other settings
    // panel: real blur + light tint; dark frost + white text /
    // light frost + black text.
    BOOL panelDark=self.window.traitCollection.userInterfaceStyle==UIUserInterfaceStyleDark;
    UIColor *panelFG=panelDark?UIColor.whiteColor:UIColor.blackColor;
    UIBlurEffect *frost=[UIBlurEffect effectWithStyle:panelDark
        ? UIBlurEffectStyleSystemThinMaterialDark
        : UIBlurEffectStyleSystemThinMaterialLight];
    UIVisualEffectView *frostView=[[UIVisualEffectView alloc] initWithEffect:frost];
    frostView.frame=panel.bounds;
    frostView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    frostView.userInteractionEnabled=NO;
    frostView.layer.cornerRadius=20;
    frostView.layer.masksToBounds=YES;
    [panel addSubview:frostView];
    panel.backgroundColor=panelDark
        ? [UIColor colorWithRed:.05 green:.05 blue:.07 alpha:.30]
        : [UIColor colorWithWhite:1.0 alpha:.28];
    panel.layer.cornerRadius=20;
    panel.layer.borderWidth=1;
    panel.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:panelDark?.35:.55].CGColor;
    panel.layer.shadowColor=UIColor.blackColor.CGColor;
    panel.layer.shadowOpacity=.18; panel.layer.shadowRadius=10;
    panel.layer.shadowOffset=CGSizeMake(0,3);
    panel.layer.shadowPath=[UIBezierPath bezierPathWithRoundedRect:panel.bounds cornerRadius:20].CGPath;
    // All orb settings inline (size / flash / color), no secondary menu.
    UIView *content=[[UIView alloc] initWithFrame:CGRectMake(0,0,panelW,panelH)];
    [panel addSubview:content];
    {
    UILabel *title=[[UILabel alloc] initWithFrame:CGRectMake(16,12,150,22)];
    title.text=@"悬浮球大小";
    title.textColor=panelFG;
    title.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    [content addSubview:title];
    UILabel *value=[[UILabel alloc] initWithFrame:CGRectMake(panelW-58,12,42,22)];
    value.text=[NSString stringWithFormat:@"%.0f",self.orbSize];
    value.textColor=[panelFG colorWithAlphaComponent:.82];
    value.font=[UIFont systemFontOfSize:14 weight:UIFontWeightMedium];
    value.textAlignment=NSTextAlignmentRight;
    [content addSubview:value];
    self.orbSizeValueLabel=value;
    UISlider *slider=[[UISlider alloc] initWithFrame:CGRectMake(16,38,panelW-32,30)];
    slider.minimumValue=40; slider.maximumValue=72; slider.value=self.orbSize;
    slider.continuous=YES;
    slider.minimumTrackTintColor=panelFG;
    slider.maximumTrackTintColor=[panelFG colorWithAlphaComponent:.30];
    [slider addTarget:self action:@selector(fm_orbSizeChanged:) forControlEvents:UIControlEventValueChanged];
    [content addSubview:slider];
    }
    {
    UILabel *flashTitle=[[UILabel alloc] initWithFrame:CGRectMake(16,72,130,22)];
    flashTitle.text=@"闪烁间隔";
    flashTitle.textColor=panelFG;
    flashTitle.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    [content addSubview:flashTitle];
    UILabel *flashValue=[[UILabel alloc] initWithFrame:CGRectMake(panelW-74,72,58,22)];
    flashValue.text=[NSString stringWithFormat:@"%.2fs",self.orbFlashInterval];
    flashValue.textColor=[panelFG colorWithAlphaComponent:.82];
    flashValue.font=[UIFont systemFontOfSize:14 weight:UIFontWeightMedium];
    flashValue.textAlignment=NSTextAlignmentRight;
    [content addSubview:flashValue];
    self.orbFlashValueLabel=flashValue;
    UISlider *flashSlider=[[UISlider alloc] initWithFrame:CGRectMake(16,98,panelW-32,30)];
    flashSlider.minimumValue=.20; flashSlider.maximumValue=2.0;
    flashSlider.value=self.orbFlashInterval;
    flashSlider.continuous=YES;
    flashSlider.minimumTrackTintColor=panelFG;
    flashSlider.maximumTrackTintColor=[panelFG colorWithAlphaComponent:.30];
    [flashSlider addTarget:self action:@selector(fm_orbFlashIntervalChanged:) forControlEvents:UIControlEventValueChanged];
    [content addSubview:flashSlider];
    }
    {
    UILabel *fadeTitle=[[UILabel alloc] initWithFrame:CGRectMake(16,134,130,22)];
    fadeTitle.text=@"淡化时间";
    fadeTitle.textColor=panelFG;
    fadeTitle.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    [content addSubview:fadeTitle];
    UILabel *fadeValue=[[UILabel alloc] initWithFrame:CGRectMake(panelW-74,134,58,22)];
    fadeValue.text=[NSString stringWithFormat:@"%.0fs",self.orbFadeDelay];
    fadeValue.textColor=[panelFG colorWithAlphaComponent:.82];
    fadeValue.font=[UIFont systemFontOfSize:14 weight:UIFontWeightMedium];
    fadeValue.textAlignment=NSTextAlignmentRight;
    [content addSubview:fadeValue];
    self.orbFadeValueLabel=fadeValue;
    UISlider *fadeSlider=[[UISlider alloc] initWithFrame:CGRectMake(16,160,panelW-32,30)];
    fadeSlider.minimumValue=3; fadeSlider.maximumValue=60;
    fadeSlider.value=self.orbFadeDelay;
    fadeSlider.continuous=YES;
    fadeSlider.minimumTrackTintColor=panelFG;
    fadeSlider.maximumTrackTintColor=[panelFG colorWithAlphaComponent:.30];
    [fadeSlider addTarget:self action:@selector(fm_orbFadeDelayChanged:) forControlEvents:UIControlEventValueChanged];
    [content addSubview:fadeSlider];
    }
    {
    UILabel *colorTitle=[[UILabel alloc] initWithFrame:CGRectMake(16,194,150,22)];
    colorTitle.text=@"悬浮球颜色";
    colorTitle.textColor=panelFG;
    colorTitle.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    [content addSubview:colorTitle];
    NSArray<UIColor *> *colors=@[
        [UIColor.whiteColor colorWithAlphaComponent:.95],
        [UIColor colorWithRed:.08 green:.08 blue:.10 alpha:.96],
        [UIColor colorWithRed:.10 green:.48 blue:1.0 alpha:.96],
        [UIColor colorWithRed:.16 green:.78 blue:.42 alpha:.96],
        [UIColor colorWithRed:1.0 green:.52 blue:.12 alpha:.96],
        [UIColor colorWithRed:1.0 green:.32 blue:.58 alpha:.96],
        [UIColor colorWithRed:.58 green:.34 blue:1.0 alpha:.96]];
    CGFloat swatch=24, gap=(panelW-32-swatch*7)/6.0;
    for(NSInteger i=0;i<7;i++) {
        UIButton *swatchButton=[UIButton buttonWithType:UIButtonTypeCustom];
        swatchButton.tag=9300+i;
        swatchButton.frame=CGRectMake(16+i*(swatch+gap),222,swatch,swatch);
        swatchButton.backgroundColor=colors[i];
        swatchButton.layer.cornerRadius=swatch*.5;
        swatchButton.layer.borderWidth=(i==self.orbColorIndex)?2.5:1.0;
        swatchButton.layer.borderColor=[panelFG colorWithAlphaComponent:
            (i==self.orbColorIndex)?.95:.35].CGColor;
        [swatchButton addTarget:self action:@selector(fm_orbColorTapped:) forControlEvents:UIControlEventTouchUpInside];
        [swatchButton addTarget:self action:@selector(fm_pressDown:) forControlEvents:UIControlEventTouchDown];
        [swatchButton addTarget:self action:@selector(fm_pressUp:) forControlEvents:UIControlEventTouchUpInside|UIControlEventTouchUpOutside|UIControlEventTouchCancel];
        [content addSubview:swatchButton];
    }
    }
    panel.alpha=0;
    panel.transform=CGAffineTransformMakeScale(.96,.96);
    // Transparent full-screen catcher behind the panel: any tap
    // outside the panel closes the settings. Touches that began
    // inside (sliders / swatches / the long press itself) are
    // already tracked by those controls and never reach it.
    [self.orbSettingsCatcher removeFromSuperview];
    UIButton *catcher=[UIButton buttonWithType:UIButtonTypeCustom];
    catcher.frame=self.overlayView.bounds;
    catcher.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    catcher.backgroundColor=UIColor.clearColor;
    [catcher addTarget:self action:@selector(fm_orbSettingsOutsideTapped)
        forControlEvents:UIControlEventTouchUpInside];
    [self.overlayView addSubview:catcher];
    self.orbSettingsCatcher=catcher;
    [self.overlayView addSubview:panel];
    self.orbSettingsPanel=panel;
    [UIView animateWithDuration:.34 delay:0 usingSpringWithDamping:.86 initialSpringVelocity:.2
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{panel.alpha=1;panel.transform=CGAffineTransformIdentity;} completion:nil];
}
- (void)drawOrb {
    if(self.isPanning&&self.orb) return;
    if(self.isPanning)self.isPanning=NO;
    for(UIView *sub in [self.overlayView.subviews copy])
        if([sub isKindOfClass:[FMHitButton class]] || sub.tag==9200 || sub==self.orb)
            [sub removeFromSuperview];
    [self.orb removeFromSuperview];
    self.orb=nil;
    CGRect f=[self orbFrame];
    FMHitButton *button=[FMHitButton buttonWithType:UIButtonTypeCustom];
    button.tag=9200;
    button.hitExtendsRight=self.left;
    button.frame=f;
    button.backgroundColor=UIColor.clearColor;
    // Apple AssistiveTouch style.
    CGFloat dotSize=MAX(24,f.size.width-4);
    UIView *dot=[[UIView alloc] initWithFrame:CGRectMake((f.size.width-dotSize)/2,(f.size.height-dotSize)/2,dotSize,dotSize)];
    dot.userInteractionEnabled=NO;
    dot.backgroundColor=[UIColor colorWithWhite:.18 alpha:.55];
    dot.layer.cornerRadius=dotSize*.5;
    dot.layer.borderWidth=0.5;
    dot.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.35].CGColor;
    dot.layer.shadowColor=UIColor.blackColor.CGColor;
    dot.layer.shadowOpacity=.25;
    dot.layer.shadowRadius=4;
    dot.layer.shadowOffset=CGSizeMake(0,1);
    dot.layer.shadowPath=[UIBezierPath bezierPathWithOvalInRect:dot.bounds].CGPath;
    CGFloat ringInset=dotSize*7.0/48.0, ringSize=dotSize*34.0/48.0;
    UIView *ring=[[UIView alloc] initWithFrame:CGRectMake(ringInset,ringInset,ringSize,ringSize)];
    ring.userInteractionEnabled=NO;
    ring.backgroundColor=UIColor.clearColor;
    ring.layer.cornerRadius=ringSize*.5;
    ring.layer.borderWidth=MAX(1.5,dotSize*2.0/48.0);
    ring.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.55].CGColor;
    [dot addSubview:ring];
    // Smaller colour area: core 20/48 -> 13/48 of the dot, centred.
    CGFloat coreSize=dotSize*13.0/48.0, coreInset=(dotSize-coreSize)*.5;
    UIView *core=[[UIView alloc] initWithFrame:CGRectMake(coreInset,coreInset,coreSize,coreSize)];
    core.userInteractionEnabled=NO;
    core.backgroundColor=[self orbCoreColor];
    core.layer.cornerRadius=coreSize*.5;
    core.tag=9203; ring.tag=9202; dot.tag=9201;
    [dot addSubview:core];
    // Faded ball stays stopped until the wake tap: don't start
    // the three flash animations only to remove them below.
    if(!self.orbFaded || [self taskSwitcherIsPresenting])
        [self startOrbDynamicFlash:core ring:ring];
    [button addSubview:dot];
    button.accessibilityLabel=@"小白点";
    button.accessibilityHint=@"单击返回宿主，双击打开后台多任务卡片，拖动移动位置，长按调节大小和颜色";
    [button addTarget:self action:@selector(fm_dotTouchDown) forControlEvents:UIControlEventTouchDown];
    [button addTarget:self action:@selector(fm_dotTouchUpInside) forControlEvents:UIControlEventTouchUpInside];
    [button addTarget:self action:@selector(fm_dotTouchCancelled)
        forControlEvents:UIControlEventTouchUpOutside|UIControlEventTouchCancel];
    UIPanGestureRecognizer *pan=[[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(fm_dotPan:)];
    pan.cancelsTouchesInView=YES;
    pan.delaysTouchesBegan=NO;
    pan.delaysTouchesEnded=NO;
    [button addGestureRecognizer:pan];
    UILongPressGestureRecognizer *longPress=[[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(fm_dotLongPress:)];
    longPress.minimumPressDuration=.85;
    // 12pt was tighter than a resting finger's natural drift:
    // the long press failed, the pan took over, and the tap was
    // eaten. 24pt still separates it from a deliberate drag.
    longPress.allowableMovement=24;
    longPress.cancelsTouchesInView=YES;
    longPress.delaysTouchesBegan=NO;
    longPress.delaysTouchesEnded=NO;
    [button addGestureRecognizer:longPress];
    button.alpha=([self taskSwitcherIsPresenting] || !self.orbFaded)?1:.35;
    [self.overlayView addSubview:button];
    self.orb=button;
    BOOL wasLandscape=self.orbWasLandscape;
    [self noteOrbOrientation];
    // Entering landscape fades via noteOrbOrientation itself.
    if((wasLandscape || ![self orbIsLandscape]) &&
       !self.orbFaded && !self.orbSettingsPanel) [self scheduleOrbFade];
}
- (void)fm_dotTouchDown {
    // Faded ball wakes on touch DOWN, not after release: opacity and
    // flash return immediately. This touch still does nothing else.
    // Pressing while awake cancels the idle-fade timer: fading at
    // the 10s mark mid-press used to swallow this tap as a wake tap.
    // A second press inside the double-tap window also cancels the
    // pending single now (not on release), so a slower second
    // release still counts as double instead of two singles.
    if(!self.orbFaded) {
        self.fadeGeneration++;
        // Only a press down inside the 0.26s window is a double-tap
        // candidate and cancels the pending single. A later press
        // leaves the pending single to fire on schedule (responsive)
        // and starts a fresh tap cycle on release.
        NSTimeInterval now=[NSDate timeIntervalSinceReferenceDate];
        if(FMDotLastTapTime>0 && now-FMDotLastTapTime<0.26) {
            FMDotPendingDouble=YES;
            FMDotPendingDoubleDownTime=now;
            FMDotTapGeneration++;
        }
    }
    if(self.orbFaded && !self.orbSettingsPanel && ![self taskSwitcherIsPresenting]) {
        // Wake AND let this same tap count (user: faded ball
        // needed several clicks before anything happened -- the
        // wake-only first tap read as a missed tap). No suppress:
        // TouchUpInside resolves single/double as usual, and a
        // drifted wake tap is recovered by the pan handler.
        FMDotWakeTouch=YES;
        [self wakeOrb];
        [self animateOrbTap:NO];
    }
}
- (void)fm_dotTouchCancelled {
    // Touch slid off / was cancelled by a gesture or the system:
    // never leave suppress/wake flags set, or the NEXT tap is
    // silently eaten (a classic "sometimes it doesn't work").
    // No TouchUpInside follows a cancel, so clearing is safe even
    // while a pan/long-press is in progress.
    FMDotSuppressTap=NO; FMDotWakeTouch=NO; FMDotPendingDouble=NO;
    // TouchDown cancelled the idle-fade timer; a cancel has no
    // TouchUpInside to reschedule it, so the ball would never
    // fade again until the next successful tap/drag.
    if(!self.orbFaded && !self.orbSettingsPanel) [self scheduleOrbFade];
}
- (void)fm_dotTouchUpInside {
    // Pressing the floating ball also exits grid/source jiggle
    // (reorder) mode if either page is in it; harmless otherwise.
    // Posted on the tap itself, before single/double resolution,
    // so it works for single, double and wake taps alike.
    [NSNotificationCenter.defaultCenter
        postNotificationName:@"LCExitJiggleNotification" object:nil];
    if(self.orbSettingsPanel) {
        FMDotSuppressTap=NO; FMDotLastTapTime=0; FMDotTapGeneration++; FMDotPendingDouble=NO;
        [self animateOrbTap:NO];
        [self hideOrbSettingsPanel];
        return;
    }
    if(FMDotSuppressTap) { FMDotSuppressTap=NO; FMDotWakeTouch=NO; FMDotLastTapTime=0; FMDotPendingDouble=NO; return; }
    FMDotWakeTouch=NO; // wake tap counts as a normal tap now
    if([self taskSwitcherIsPresenting]) { self.orbFaded=NO; if(self.orb) self.orb.alpha=1; }
    if(self.orbFaded) {
        // Dimmed ball: first tap only wakes it, no single/double action.
        FMDotLastTapTime=0; FMDotTapGeneration++; FMDotPendingDouble=NO;
        [self animateOrbTap:NO];
        [self wakeOrb];
        return;
    }
    [self scheduleOrbFade];
    NSTimeInterval now=[NSDate timeIntervalSinceReferenceDate];
    // 0.26s double-tap window: 0.22 was tighter than a normal
    // double tap, so doubles landed as two singles / no reaction.
    // Doubles stay reliable because the window is
    // judged on the second press DOWN (FMDotPendingDouble), not
    // on its release. 0.16s was tighter than a normal human
    // double tap. The bounce plays instantly on the first tap.
    // A pending double whose press was held >=0.45s is not a tap
    // (long-press territory) and falls through as a fresh single.
    BOOL pendingDouble=FMDotPendingDouble &&
        now-FMDotPendingDoubleDownTime<0.45;
    FMDotPendingDouble=NO;
    if(pendingDouble ||
       (FMDotLastTapTime>0 && now-FMDotLastTapTime<0.26)) {
        FMDotLastTapTime=0; FMDotTapGeneration++;
        [self animateOrbTap:YES];
        [self fm_dotDoubleTap];
        return;
    }
    FMDotLastTapTime=now;
    [self animateOrbTap:NO];
    NSUInteger generation=++FMDotTapGeneration;
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.26*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(generation!=FMDotTapGeneration) return;
        FMDotLastTapTime=0;
        [weakSelf fm_dotSingleTap];
    });
}
- (void)fm_dotSingleTap {
    if(self.isPanning) return;
    FMDotDoubleTapGeneration++; // single tap cancels a pending card retry
    [self compactReturnHome];
}
- (void)fm_dotDoubleTap {
    if(self.isPanning) return;
    [self fm_attemptPresentCards:++FMDotDoubleTapGeneration attempt:0];
}
- (void)fm_attemptPresentCards:(NSUInteger)generation attempt:(NSUInteger)attempt {
    if(generation!=FMDotDoubleTapGeneration || self.isPanning) return;
    if([self taskSwitcherIsPresenting]) return;
    if(FMHostUI()) {
        // Enable background multitask first, then the card switcher, so
        // apps launched afterwards from the grid actually stay in the
        // background and are tracked. Each setter is attempted
        // independently: one transient failure (e.g. an app still
        // launching blocks setEnabled) must not skip the remaining
        // setters, or the state stays half-configured and every
        // double tap reports "multitask not enabled".
        NSError *error=nil,*setterError=nil;
        if(![LCOrbitMultitask isEnabled]) {
            setterError=nil;
            if(![LCOrbitMultitask setEnabled:YES error:&setterError] && !error)
                error=setterError;
        }
        if(![LCOrbitMultitask usesAdaptiveSwitcher]) {
            setterError=nil;
            if(![LCOrbitMultitask setUseAdaptiveSwitcher:YES error:&setterError] && !error)
                error=setterError;
        }
        if([LCOrbitMultitask taskSwitcherPresentation]!=0) {
            setterError=nil;
            if(![LCOrbitMultitask setTaskSwitcherPresentation:0 error:&setterError] && !error)
                error=setterError;
        }
    }
    if([self presentAdaptiveDrawer]) return;
    // One unlucky moment used to end in the "enable multitask in the
    // host" alert even when multitask was on: scene not yet
    // ForegroundActive (just returned from a guest / app switcher),
    // overlay window not re-mounted, an app still launching
    // (setEnabled/setUseAdaptiveSwitcher refuse during PendingLaunch),
    // or host-UI detection briefly stale. All are transient, so retry
    // a bounded number of times with growing gaps (total ~4.6s, no
    // polling loop) and only alert when every attempt failed, i.e.
    // multitask really cannot be enabled here.
    static const NSTimeInterval FMDotCardRetryDelays[]={.15,.3,.5,.8,1.2,1.6};
    if(attempt<sizeof(FMDotCardRetryDelays)/sizeof(FMDotCardRetryDelays[0])) {
        __weak typeof(self) weakSelf=self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
            (int64_t)(FMDotCardRetryDelays[attempt]*NSEC_PER_SEC)),
            dispatch_get_main_queue(),^{
                [weakSelf fm_attemptPresentCards:generation attempt:attempt+1];
            });
        return;
    }
    [self showMessage:@"无法打开多任务卡片" details:@"请在 LiveContainer 宿主里开启多任务后再双击小白点。"];
}
- (void)fm_dotPan:(UIPanGestureRecognizer *)gesture {
    if(!self.orb || !self.window) return;
    CGPoint translation=[gesture translationInView:self.overlayView];
    if(gesture.state==UIGestureRecognizerStateBegan) {
        FMDotSuppressTap=YES; FMDotTapGeneration++;
        FMDotDoubleTapGeneration++; // dragging cancels a pending card retry
        _panStartTime=[NSDate timeIntervalSinceReferenceDate];
        _panMaxTranslation=hypot(translation.x,translation.y);
        if(self.orbSettingsPanel) { self.panSuppressed=YES; return; }
        if(self.orbFaded) [self wakeOrb];
        // A wake touch that drifts is a tap/drag like any other:
        // suppressing the pan here ate drifted wake taps whole.
        self.isPanning=YES; _panOrb=self.orb;
        // Grabbing mid-snap: start from the on-screen (presentation)
        // centre and drop the snap, or the ball jumps to the model
        // frame the animation was heading to.
        CALayer *pres=self.orb.layer.presentationLayer;
        if(pres) self.orb.center=pres.position;
        [self.orb.layer removeAllAnimations];
        _panOriginalCenter=self.orb.center;
    } else if(gesture.state==UIGestureRecognizerStateChanged) {
        _panMaxTranslation=MAX(_panMaxTranslation,hypot(translation.x,translation.y));
        if(self.panSuppressed) return;
        if(self.orb!=_panOrb) return;
        CGRect b=self.window.bounds; UIEdgeInsets safe=self.window.safeAreaInsets;
        CGFloat minY=MAX(44,safe.top+28),maxY=MAX(minY,b.size.height-MAX(44,safe.bottom+28));
        CGFloat half=MAX(20,CGRectGetWidth(self.orb.bounds)*.5);
        self.orb.center=CGPointMake(Clamp(_panOriginalCenter.x+translation.x,half,MAX(half,b.size.width-half)),
                                    Clamp(_panOriginalCenter.y+translation.y,minY,maxY));
    } else if(gesture.state==UIGestureRecognizerStateEnded ||
              gesture.state==UIGestureRecognizerStateCancelled ||
              gesture.state==UIGestureRecognizerStateFailed) {
        // The pan cancelled the button's touch, so no TouchUpInside
        // follows: always clear the suppress flag here. Leaving it
        // set ate the first tap after every drag.
        FMDotSuppressTap=NO;
        if(self.panSuppressed) { self.panSuppressed=NO; FMDotWakeTouch=NO; FMDotPendingDouble=NO; return; }
        if(!self.isPanning) return; // plain tap: pan never began
        self.isPanning=NO; _panOrb=nil;
        if(gesture.state!=UIGestureRecognizerStateEnded) FMDotPendingDouble=NO;
        if(gesture.state==UIGestureRecognizerStateEnded &&
           _panMaxTranslation<20.0 &&
           [NSDate timeIntervalSinceReferenceDate]-_panStartTime<0.50) {
            // Finger drifted just enough to start the pan during
            // what was meant as a tap: deliver the tap instead of
            // swallowing it. 12pt was below normal finger drift
            // on a small ball, so ordinary taps vanished. Snap
            // the ball back first (Changed moved it), then tap.
            // LastTapTime was left intact, so a drifted second
            // tap still counts as a double tap.
            CGRect home=[self orbFrame];
            [UIView animateWithDuration:.22 delay:0 usingSpringWithDamping:.86
                initialSpringVelocity:.2
                options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
                animations:^{self.orb.frame=home;} completion:nil];
            [self fm_dotTouchUpInside];
            return;
        }
        FMDotPendingDouble=NO; // real drag, not a drifted tap
        [self scheduleOrbFade];
        BOOL landscape=(self.window.bounds.size.width>self.window.bounds.size.height+1.0);
        self.left=self.orb.center.x<self.window.bounds.size.width*.5;
        ((FMHitButton *)self.orb).hitExtendsRight=self.left;
        CGFloat ratio=Clamp(self.orb.center.y/self.window.bounds.size.height,landscape?.15:.10,landscape?.85:.90);
        if(landscape) { self.orbYLandscape=ratio; SetPref(@"orbYLandscape",@(ratio)); }
        else { self.orbY=ratio; SetPref(@"orbY",@(ratio)); }
        SetPref(@"onLeft",@(self.left));
        CGRect destination=[self orbFrame];
        // Native momentum: the snap spring inherits the flick
        // velocity (projected on the snap direction, normalised
        // by distance) instead of a fixed .2, so a hard flick
        // lands fast and a slow release settles gently.
        CGFloat springVelocity=.2;
        if(gesture.state==UIGestureRecognizerStateEnded) {
            CGPoint vel=[gesture velocityInView:self.overlayView];
            CGFloat dx=CGRectGetMidX(destination)-self.orb.center.x;
            CGFloat dy=CGRectGetMidY(destination)-self.orb.center.y;
            CGFloat dist=hypot(dx,dy);
            if(dist>1) springVelocity=Clamp((vel.x*dx+vel.y*dy)/dist/dist,-2,4);
        }
        [UIView animateWithDuration:.34 delay:0 usingSpringWithDamping:.86 initialSpringVelocity:springVelocity
            options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
            animations:^{self.orb.frame=destination;} completion:nil];
    }
}
- (BOOL)guestIsForeground {
    // The active multitask window is the direct evidence a guest app
    // is in front. Background keep-alive guests have it cleared by
    // showHome/didHideWindow, so they do not count here.
    if([LCOrbitMultitask activeWindow]) return YES;
    if([LCOrbitMultitask usesNativeTaskWindows]) {
        for(NSDictionary *task in [LCOrbitMultitask runningTasks])
            if([task[@"active"] boolValue]) return YES;
        return NO;
    }
    // Classic mode (multitask config off): activeWindow reads nil,
    // so fall back to a recorded guest window visibly covering the
    // screen. Background guests are hidden by showHome, and a small
    // PiP guest does not count as foreground.
    CGSize screen=self.window.bounds.size;
    for(id guest in [LCOrbitMultitask windows]) {
        UIView *view=[guest isKindOfClass:UIViewController.class]
            ? [(UIViewController *)guest view] : nil;
        if(view && view.window && !view.hidden && view.alpha>.99 &&
           view.bounds.size.width>screen.width*.8 &&
           view.bounds.size.height>screen.height*.8)
            return YES;
    }
    return NO;
}
// ---- Apple-native gesture scheme ----
// Bottom bar, iOS style: swipe up = back to desktop, swipe up and
// pause (or push further up) = multitask cards, swipe sideways on
// the bar = switch between recent apps. The orb's single/double
// tap keep working exactly as before, and every action reuses the
// existing paths (compactReturnHome / card presentation /
// activateTask), so video pause-resume and music keepalive /
// arbitration behaviour are unchanged.
- (void)fm_applyOrbVisibility {
    if(!self.orb) return;
    // Hidden on module / host settings / source pages; shown on
    // the App page, inside guests and on the card page.
    BOOL hide=self.orbHiddenOnHostPage && FMHostUI() &&
              ![self guestIsForeground] && ![self taskSwitcherIsPresenting] &&
              !self.orbSettingsPanel;
    if(self.orb.hidden!=hide) self.orb.hidden=hide;
    if(!hide && !self.orb.userInteractionEnabled) self.orb.userInteractionEnabled=YES;
}
- (BOOL)fm_homeGestureActive {
    if(self.orbSettingsPanel) return NO;
    if([self taskSwitcherIsPresenting]) return YES;
    if(!FMHostUI()) return YES; // classic mode: we are inside the guest
    return [self guestIsForeground];
}
- (void)fm_ensureHomeStrip {
    if(!self.overlayView) return;
    if(self.homeStrip && self.homeStrip.superview==self.overlayView) return;
    [self.homeStrip removeFromSuperview];
    FMHomeStripView *strip=[FMHomeStripView new];
    strip.backgroundColor=UIColor.clearColor;
    // Strip alpha stays 1 (the pass-through layer skips alpha~0
    // subviews, which would kill the gesture); only the bar fades.
    UIView *bar=[UIView new];
    bar.alpha=0;
    bar.userInteractionEnabled=NO;
    bar.backgroundColor=[UIColor colorWithWhite:1 alpha:.92];
    bar.layer.borderWidth=.5;
    bar.layer.borderColor=[UIColor colorWithWhite:0 alpha:.10].CGColor;
    bar.layer.shadowColor=UIColor.blackColor.CGColor;
    bar.layer.shadowOpacity=.35;
    bar.layer.shadowRadius=3;
    bar.layer.shadowOffset=CGSizeMake(0,1);
    [strip addSubview:bar];
    strip.bar=bar;
    __weak typeof(self) weakSelf=self;
    strip.activeCheck=^BOOL{ return [weakSelf fm_homeGestureActive]; };
    UIPanGestureRecognizer *pan=[[UIPanGestureRecognizer alloc]
        initWithTarget:self action:@selector(fm_homePan:)];
    pan.cancelsTouchesInView=YES;
    pan.delaysTouchesBegan=NO;
    pan.delaysTouchesEnded=NO;
    [strip addGestureRecognizer:pan];
    // Bottom of the overlay stack: orb and settings stay above it.
    [self.overlayView insertSubview:strip atIndex:0];
    self.homeStrip=strip;
}
- (void)fm_refreshHomeStrip {
    if(!self.overlayView || !self.window) return;
    [self fm_ensureHomeStrip];
    // Authoritative size, same rule as orbFrame (stale swapped
    // bounds after rotation must not misplace the strip).
    CGSize screenSize=UIScreen.mainScreen.bounds.size;
    CGFloat shortSide=MIN(screenSize.width,screenSize.height);
    CGFloat longSide=MAX(screenSize.width,screenSize.height);
    CGSize size=[self orbIsLandscape]?CGSizeMake(longSide,shortSide)
                                     :CGSizeMake(shortSide,longSide);
    if(shortSide<=0 || longSide<=0) size=self.window.bounds.size;
    self.homeStrip.frame=CGRectMake(0,size.height-40,size.width,40);
    [self fm_ensureEdgeStrips];
    // Side bands stop above the home band so the corners belong
    // to the swipe-up gesture.
    self.edgeStripL.frame=CGRectMake(0,0,28,size.height-40);
    self.edgeStripR.frame=CGRectMake(size.width-28,0,28,size.height-40);
    [self.homeStrip setNeedsLayout];
    [self fm_applyOrbVisibility];
    BOOL active=[self fm_homeGestureActive];
    // Defer the bottom system gesture exactly while the strip
    // is live, so the swipe up reaches fm_homePan: instead of
    // exiting the host. On the desktop this turns back off.
    FMUpdateSystemGestureDeferral(active);
    // A refresh can run a beat before the guest actually becomes
    // foreground (activeWindow not set yet) and nothing refreshes
    // again afterwards, leaving deferral off in the guest. One
    // throttled delayed recheck covers that transition; the
    // delayed pass itself is inside the throttle window, so it
    // does not reschedule.
    static NSTimeInterval lastRecheckSchedule=0;
    NSTimeInterval now=CFAbsoluteTimeGetCurrent();
    if(now-lastRecheckSchedule>1.5) {
        lastRecheckSchedule=now;
        __weak typeof(self) weakSelf=self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.6*NSEC_PER_SEC)),
                       dispatch_get_main_queue(),^{[weakSelf fm_refreshHomeStrip];});
    }
    CGFloat target=active?1:0;
    if(fabs(self.homeStrip.bar.alpha-target)>.01)
        [UIView animateWithDuration:.25 delay:0
            options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
            animations:^{self.homeStrip.bar.alpha=target;} completion:nil];
}
- (void)fm_homeHaptic:(BOOL)medium {
    UIImpactFeedbackGenerator *gen=[[UIImpactFeedbackGenerator alloc]
        initWithStyle:medium?UIImpactFeedbackStyleMedium:UIImpactFeedbackStyleLight];
    [gen prepare];
    [gen impactOccurred];
}
- (void)fm_homeResetBar {
    self.homeDwellGeneration++;
    if(!self.homeStrip) return;
    [UIView animateWithDuration:.32 delay:0 usingSpringWithDamping:.86
        initialSpringVelocity:.4
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{self.homeStrip.bar.transform=CGAffineTransformIdentity;}
        completion:nil];
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.45*NSEC_PER_SEC)),
                   dispatch_get_main_queue(),^{[weakSelf fm_refreshHomeStrip];});
}
- (void)fm_homeShowCards {
    if(_homeTriggered || [self taskSwitcherIsPresenting]) return;
    _homeTriggered=YES;
    [self fm_homeHaptic:YES];
    [self fm_homeResetBar];
    [self fm_dotDoubleTap]; // same bounded-retry presentation as double tap
}
- (BOOL)fm_homeSwitchAppToOlder:(BOOL)toOlder {
    NSArray<NSDictionary *> *tasks=[LCOrbitMultitask runningTasks];
    if(tasks.count<2) return NO;
    // Most recent first; native tasks may lack lastActivated and
    // keep their returned order among themselves.
    tasks=[tasks sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b){
        double ta=[a[@"lastActivated"] doubleValue],tb=[b[@"lastActivated"] doubleValue];
        return ta<tb?NSOrderedDescending:(ta>tb?NSOrderedAscending:NSOrderedSame);
    }];
    NSInteger current=0;
    for(NSInteger i=0;i<(NSInteger)tasks.count;i++)
        if([tasks[i][@"active"] boolValue]) { current=i; break; }
    NSInteger count=(NSInteger)tasks.count;
    NSInteger target=toOlder?(current+1)%count:(current-1+count)%count;
    if(target==current) return NO;
    NSError *error=nil;
    // activateTask grants foreground/resume and runs the usual
    // arbitration, exactly like picking the card in multitask.
    return [LCOrbitMultitask activateTask:tasks[target] error:&error];
}
- (void)fm_homePan:(UIPanGestureRecognizer *)gesture {
    if(!self.homeStrip) return;
    CGPoint t=[gesture translationInView:self.overlayView];
    CGPoint v=[gesture velocityInView:self.overlayView];
    if(gesture.state==UIGestureRecognizerStateBegan) {
        _homeMode=0; _homeTriggered=NO; _homeCrossedHome=NO;
        _homeLastTranslation=CGPointZero;
        self.homeDwellGeneration++;
        // Bar may be stale-hidden if visibility sync missed a
        // transition; the gesture itself proves it should show.
        [self.homeStrip.bar.layer removeAllAnimations];
        self.homeStrip.bar.alpha=1;
        return;
    }
    if(gesture.state==UIGestureRecognizerStateChanged) {
        _homeLastTranslation=t;
        if(_homeTriggered) return;
        if(_homeMode==0) {
            if(fabs(t.y)>10 && fabs(t.y)>=fabs(t.x)) _homeMode=1;
            else if(fabs(t.x)>10 && fabs(t.x)>fabs(t.y)) _homeMode=2;
            else return;
        }
        UIView *bar=self.homeStrip.bar;
        if(_homeMode==1) {
            CGFloat up=MAX(0,-t.y);
            CGFloat ty=-MIN(up*.55,120);
            CGFloat sx=1+MIN(up,160)/700.0;
            bar.transform=CGAffineTransformConcat(
                CGAffineTransformMakeScale(sx,1),
                CGAffineTransformMakeTranslation(0,ty));
            BOOL cards=[self taskSwitcherIsPresenting];
            if(!_homeCrossedHome && up>=44) {
                _homeCrossedHome=YES;
                [self fm_homeHaptic:NO];
            } else if(_homeCrossedHome && up<34) {
                _homeCrossedHome=NO;
            }
            if(cards) return; // on the card page, up-release just dismisses
            // Push further up: straight into multitask, no pause needed.
            if(up>=150) { [self fm_homeShowCards]; return; }
            // Swipe up and pause: arm a dwell check once past the
            // home threshold; still held up and slowing = cards.
            if(up>=80) {
                NSUInteger generation=++self.homeDwellGeneration;
                __weak typeof(self) weakSelf=self;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.28*NSEC_PER_SEC)),
                               dispatch_get_main_queue(),^{
                    FMManager *strongSelf=weakSelf;
                    if(!strongSelf || generation!=strongSelf.homeDwellGeneration) return;
                    if(strongSelf->_homeMode==1 && !strongSelf->_homeTriggered &&
                       -strongSelf->_homeLastTranslation.y>=68)
                        [strongSelf fm_homeShowCards];
                });
            } else if(up<62) {
                self.homeDwellGeneration++; // slid back down: disarm
            }
        } else {
            CGFloat tx=Clamp(t.x*.6,-90,90);
            bar.transform=CGAffineTransformMakeTranslation(tx,0);
        }
        return;
    }
    if(gesture.state==UIGestureRecognizerStateEnded ||
       gesture.state==UIGestureRecognizerStateCancelled ||
       gesture.state==UIGestureRecognizerStateFailed) {
        BOOL ended=gesture.state==UIGestureRecognizerStateEnded;
        NSInteger mode=_homeMode;
        _homeMode=0;
        self.homeDwellGeneration++;
        if(_homeTriggered || !ended) { [self fm_homeResetBar]; return; }
        if(mode==1) {
            CGFloat up=-t.y;
            if(up>=44 || (up>=20 && v.y<=-500)) {
                [self fm_homeHaptic:NO];
                [self fm_homeResetBar];
                // Guest: back to desktop (previous host page).
                // Card page: close cards back to the previous page.
                [self compactReturnHome];
                return;
            }
        } else if(mode==2 && ![self taskSwitcherIsPresenting]) {
            if(fabs(t.x)>=44 || (fabs(t.x)>=20 && fabs(v.x)>=500)) {
                // Swipe right = previous (older) app, left = newer,
                // wrapping around like the iOS home bar.
                if([self fm_homeSwitchAppToOlder:t.x>0]) [self fm_homeHaptic:NO];
                [self fm_homeResetBar];
                return;
            }
        }
        [self fm_homeResetBar];
    }
}
- (BOOL)fm_edgeGestureActive {
    if(self.orbSettingsPanel) return NO;
    if([self taskSwitcherIsPresenting]) return NO; // card swipe owns edges
    if(!FMHostUI()) return YES; // classic mode: inside the guest
    return [self guestIsForeground];
}
- (void)fm_ensureEdgeStrips {
    if(!self.overlayView) return;
    if(self.edgeStripL && self.edgeStripL.superview==self.overlayView &&
       self.edgeStripR && self.edgeStripR.superview==self.overlayView) return;
    [self.edgeStripL removeFromSuperview];
    [self.edgeStripR removeFromSuperview];
    [self.edgeArcL removeFromSuperview];
    [self.edgeArcR removeFromSuperview];
    __weak typeof(self) weakSelf=self;
    for(int side=0;side<2;side++) {
        FMEdgeStripView *strip=[FMEdgeStripView new];
        strip.backgroundColor=UIColor.clearColor;
        strip.activeCheck=^BOOL{ return [weakSelf fm_edgeGestureActive]; };
        UIPanGestureRecognizer *pan=[[UIPanGestureRecognizer alloc]
            initWithTarget:self action:@selector(fm_edgePan:)];
        pan.cancelsTouchesInView=YES;
        pan.delaysTouchesBegan=NO;
        pan.delaysTouchesEnded=NO;
        [strip addGestureRecognizer:pan];
        [self.overlayView insertSubview:strip atIndex:0];
        FMEdgeArcView *arc=[FMEdgeArcView new];
        arc.leftSide=(side==0);
        [self.overlayView addSubview:arc];
        if(side==0) { self.edgeStripL=strip; self.edgeArcL=arc; }
        else { self.edgeStripR=strip; self.edgeArcR=arc; }
    }
    // Orb and settings panel stay above the strips/arcs.
    if(self.orb) [self.overlayView bringSubviewToFront:self.orb];
    if(self.orbSettingsPanel) [self.overlayView bringSubviewToFront:self.orbSettingsPanel];
}
- (void)fm_edgeResetArc {
    FMEdgeArcView *arc=_edgeLeft?self.edgeArcL:self.edgeArcR;
    if(!arc) return;
    [UIView animateWithDuration:.22 delay:0
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{arc.alpha=0;} completion:nil];
}
- (void)fm_edgePan:(UIPanGestureRecognizer *)gesture {
    CGPoint t=[gesture translationInView:self.overlayView];
    CGPoint v=[gesture velocityInView:self.overlayView];
    CGPoint loc=[gesture locationInView:self.overlayView];
    CGFloat screenW=self.overlayView.bounds.size.width;
    CGFloat screenH=self.overlayView.bounds.size.height;
    if(gesture.state==UIGestureRecognizerStateBegan) {
        _edgeLeft=(gesture.view==self.edgeStripL);
        _edgeDead=NO; _edgeCrossed=NO;
        return;
    }
    CGFloat inward=_edgeLeft?t.x:-t.x;
    CGFloat inwardVel=_edgeLeft?v.x:-v.x;
    if(gesture.state==UIGestureRecognizerStateChanged) {
        if(_edgeDead) return;
        if(fabs(t.y)>fabs(t.x)*1.4 && inward<20) {
            _edgeDead=YES; // vertical scroll starting at the edge
            [self fm_edgeResetArc];
            return;
        }
        CGFloat progress=Clamp(inward/56.0,0,1);
        FMEdgeArcView *arc=_edgeLeft?self.edgeArcL:self.edgeArcR;
        CGFloat w=20+28*progress, h=170+50*progress;
        CGFloat y=Clamp(loc.y-h*.5,0,MAX(0,screenH-h));
        [arc.layer removeAllAnimations];
        arc.frame=CGRectMake(_edgeLeft?0:screenW-w,y,w,h);
        arc.alpha=.35+.65*progress;
        [arc setNeedsDisplay];
        [arc setNeedsLayout];
        if(!_edgeCrossed && inward>=48) {
            _edgeCrossed=YES;
            [self fm_homeHaptic:NO];
        } else if(_edgeCrossed && inward<38) {
            _edgeCrossed=NO;
        }
        return;
    }
    if(gesture.state==UIGestureRecognizerStateEnded ||
       gesture.state==UIGestureRecognizerStateCancelled ||
       gesture.state==UIGestureRecognizerStateFailed) {
        BOOL ended=gesture.state==UIGestureRecognizerStateEnded;
        [self fm_edgeResetArc];
        if(ended && !_edgeDead &&
           (inward>=48 || (inward>=24 && inwardVel>=500))) {
            [self fm_homeHaptic:NO];
            [self fm_edgeBackAction];
        }
    }
}
- (BOOL)fm_backInViewController:(UIViewController *)vc depth:(NSInteger)depth {
    if(!vc || depth>12) return NO;
    UIViewController *presented=vc.presentedViewController;
    if(presented && ![presented isKindOfClass:UIAlertController.class]) {
        [vc dismissViewControllerAnimated:YES completion:nil];
        return YES;
    }
    if([vc isKindOfClass:UINavigationController.class]) {
        UINavigationController *nav=(UINavigationController *)vc;
        if(nav.viewControllers.count>1) {
            [nav popViewControllerAnimated:YES];
            return YES;
        }
        return [self fm_backInViewController:nav.topViewController depth:depth+1];
    }
    if([vc isKindOfClass:UITabBarController.class])
        return [self fm_backInViewController:
            ((UITabBarController *)vc).selectedViewController depth:depth+1];
    for(UIViewController *child in vc.childViewControllers.reverseObjectEnumerator)
        if([self fm_backInViewController:child depth:depth+1]) return YES;
    return NO;
}
- (void)fm_edgeBackAction {
    // Frontmost normal window only: that is the guest. Checking
    // windows behind it could pop the host's own navigation stack
    // when the guest (e.g. Flutter) has no native stack to pop.
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(![scene isKindOfClass:UIWindowScene.class]) continue;
        if(scene.activationState!=UISceneActivationStateForegroundActive) continue;
        for(UIWindow *window in ((UIWindowScene *)scene).windows.reverseObjectEnumerator) {
            if(window.hidden || window.windowLevel!=UIWindowLevelNormal ||
               !window.rootViewController) continue;
            if([self fm_backInViewController:window.rootViewController depth:0])
                return;
            break; // frontmost guest window had nothing to pop
        }
        break;
    }
    // Root page (or no native stack): back to the previous host page,
    // same path as orb single tap / swipe up.
    [self compactReturnHome];
}
- (void)compactReturnHome {
    // Single tap depends on where the ball was tapped:
    // - multitask cards: close the cards and return to the page
    //   that was showing before them (guest or host page), not home;
    // - inside a guest app: return to the host page that was
    //   showing before the app, keeping its tab and grid screen;
    // - host App sub/privacy screen only: jump to the home screen.
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.45*NSEC_PER_SEC)),
                   dispatch_get_main_queue(),^{[weakSelf fm_refreshHomeStrip];});
    if([self taskSwitcherIsPresenting]) {
        [LCOrbitTaskSwitcher dismissAnimated];
        return;
    }
    if([LCOrbitMultitask isEnabled] || FMHostUI()) {
        if([self guestIsForeground]) {
            // Back to the previous host page as-is. Do NOT post the
            // go-home-page notification here: after showHome the
            // grid overlay is on screen again and would honour it,
            // landing on the home screen instead of the previous
            // sub/privacy screen or tab.
            [LCOrbitMultitask showHome];
        } else {
            // Already on a host page: only the App grid may jump to
            // its home screen, and it ignores this on other tabs.
            // No showHome here, so no presentation re-sync can snap
            // the page back or disturb the bottom bar.
            // The grid re-asserts the landing itself shortly after,
            // so no delayed re-post is needed here.
            [NSNotificationCenter.defaultCenter
                postNotificationName:@"LCSimpleGridGoHomePageNotification"
                              object:nil];
        }
        if(!self.orb) [self drawOrb];
        else { self.orb.frame=[self orbFrame]; [self ensureOrbFlash]; }
        return;
    }
    // Classic mode: leaving the guest process for the host UI.
    // Pause positively-identified video only; music keeps playing.
    [LCOrbitMultitask pauseVideoMediaForReturnHomeFromWindow:nil bundle:GuestID()];
    NSError *error=nil;
    if(![LCOrbitGuestService launchGuestPath:@"ui" uuid:nil error:&error])
        [self showMessage:@"切换失败" details:error.localizedDescription?:@"启动失败"];
}
- (BOOL)presentAdaptiveDrawer {
    if(![LCOrbitMultitask isEnabled] || ![LCOrbitMultitask usesAdaptiveSwitcher] ||
       [LCOrbitMultitask usesNativeTaskWindows]) return NO;
    // Prefer a ForegroundActive scene: the overlay window's scene can
    // still be ForegroundInactive for a beat after returning from a
    // guest/app switcher, and presentInScene refuses non-active
    // scenes -- that refusal used to surface as the misleading
    // "enable multitask in the host" alert. A missing overlay window
    // is likewise not fatal when a foreground scene exists.
    UIWindowScene *scene=nil;
    if(self.window.windowScene.activationState==UISceneActivationStateForegroundActive)
        scene=self.window.windowScene;
    else
        scene=[self foregroundScene] ?: [LCOrbitHost activeScene] ?: self.window.windowScene;
    if(!scene || scene.activationState!=UISceneActivationStateForegroundActive)
        return NO; // transient: the double-tap retry re-attempts
    if(!self.window) [self installIfPossible];
    // Rescan/record already-running background windows before the first
    // presentation: if multitask was only just enabled (or hooks installed
    // after an app launched from the grid), TaskWindows can be empty even
    // though a background app exists. Later launches are recorded by the
    // init hook, so rescanning on every double-tap only adds delay.
    static BOOL FMBackgroundWindowsScanned=NO;
    if(!FMBackgroundWindowsScanned) {
        NSError *hooksError=nil;
        // Only latch after hooks actually installed; latching on a
        // failed first scan left background apps undiscovered forever.
        if([LCOrbitMultitask installHooksWithError:&hooksError])
            FMBackgroundWindowsScanned=YES;
        [LCOrbitMultitask refreshPresentation];
    }
    if(self.window && self.overlayView) {
        if(!self.orb) [self drawOrb]; else self.orb.frame=[self orbFrame];
    }
    NSError *error=nil;
    // apps:nil => TaskSwitcher creates no bottom Dock; it shows cards plus
    // the one-tap exit-all button instead.
    BOOL presented=[LCOrbitTaskSwitcher presentInScene:scene error:&error];
    return presented;
}
- (void)showMessage:(NSString *)title details:(NSString *)detail {
    // Never present from the orb overlay window: it is a pass-through
    // window whose hitTest only walks the root view's module layers,
    // while UIKit puts the alert's presentation container elsewhere
    // in that window -- the alert rendered but "知道了" received no
    // touches and the UI stayed locked until the host was killed.
    // Present from a normal-level window (host or guest) instead;
    // the overlay still floats above it and passes touches through
    // everywhere except the orb itself.
    UIWindowScene *scene=[self foregroundScene] ?: self.window.windowScene;
    UIViewController *presenter=nil;
    UIWindow *key=scene.keyWindow;
    if(key && key!=self.window && key.windowLevel==UIWindowLevelNormal &&
       !key.hidden && key.rootViewController)
        presenter=key.rootViewController;
    if(!presenter) {
        for(UIWindow *window in scene.windows) {
            if(window!=self.window && window.windowLevel==UIWindowLevelNormal &&
               !window.hidden && window.rootViewController) {
                presenter=window.rootViewController;break;
            }
        }
    }
    if(!presenter) presenter=self.window.rootViewController;
    for(int i=0;presenter && i<10;i++) {
        UIViewController *presented=presenter.presentedViewController;
        if(!presented) break;
        if([presented isKindOfClass:UIAlertController.class]) return; // already alerting
        presenter=presented;
    }
    if(presenter && presenter.view.window) {
        UIAlertController *alert=[UIAlertController alertControllerWithTitle:title message:detail preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"知道了" style:UIAlertActionStyleDefault handler:nil]];
        [presenter presentViewController:alert animated:YES completion:nil];
    }
}
@end

@interface LCFloatingMenuModule : NSObject <LCOrbitModule>
@property(nonatomic,strong) id launchFailureObserver;
@property(nonatomic,strong) id configurationObserver;
@end
@implementation LCFloatingMenuModule
- (NSString *)moduleIdentifier { return @"FloatingMenu"; }
- (void)orbitDidStartWithContext:(LCOrbitContext *)context {
    [FMManager shared].orbitContext=context;
    BOOL hostUI=FMHostUI();
    if(hostUI) {
        // Do not force multitask takeover on at startup (17:34 change):
        // enabling it here made the native dock surface appear. The
        // pre-17:14 builds only enabled takeover on double-tap, and
        // the enabled state persists in preferences once set.
        __weak FMManager *manager=[FMManager shared];
        self.launchFailureObserver=[NSNotificationCenter.defaultCenter addObserverForName:LCOrbitMultitaskLaunchFailedNotification
            object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
                NSError *error=note.userInfo[@"error"];
                [manager showMessage:@"多任务启动失败" details:error.localizedDescription?:@"请从 LC 检查应用。"];
            }];
        self.configurationObserver=[NSNotificationCenter.defaultCenter addObserverForName:LCOrbitMultitaskConfigurationChangedNotification
            object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
                [manager installIfPossible];
            }];
    }
    [[FMManager shared] installIfPossible];
}
- (void)orbitDidReceiveLifecycleEvent:(NSString *)event scene:(UIWindowScene *)scene {
    FMManager *manager=[FMManager shared];
    if([event isEqualToString:UISceneDidDisconnectNotification]) {
        if(scene && scene==manager.window.windowScene) [manager detachFromScene];
        return;
    }
    if([event isEqualToString:UIApplicationDidReceiveMemoryWarningNotification]) return;
    // Classic mode guest returning to foreground: resume only the
    // video this plugin auto-paused when leaving for the host.
    if(!FMHostUI() && [event isEqualToString:UIApplicationDidBecomeActiveNotification])
        [LCOrbitMultitask resumeAutoPausedVideoMediaForWindow:nil];
    if(FMHostUI() && ([event isEqualToString:UIApplicationDidBecomeActiveNotification] ||
                    [event isEqualToString:@"orbit.retry"])) {
        NSError *error=nil;
        (void)[LCOrbitStorage reloadWithError:&error];
        if([LCOrbitMultitask isEnabled]) {
            NSError *hooksError=nil;
            (void)[LCOrbitMultitask installHooksWithError:&hooksError];
        }
        [LCOrbitMultitask refreshPresentation];
    }
    [manager installIfPossible];
}
- (void)orbitWillStop {
    if(self.configurationObserver) { [NSNotificationCenter.defaultCenter removeObserver:self.configurationObserver]; self.configurationObserver=nil; }
    if(self.launchFailureObserver) { [NSNotificationCenter.defaultCenter removeObserver:self.launchFailureObserver]; self.launchFailureObserver=nil; }
    FMManager *manager=[FMManager shared];
    if(FMHostUI()) {
        [LCOrbitMultitask refreshPresentation];
        [LCOrbitMultitask forgetWindow:nil];
    }
    [manager detachFromScene];
    manager.orbitContext=nil;
}
@end
void LCFloatingMenuRegisterWithOrbit(LCOrbitCore *core) {
    FMInstallOrientationHooks();
    [core registerModule:[LCFloatingMenuModule new]];
}

// compiler-rt availability shim for the Linux cross toolchain.
int __isPlatformVersionAtLeast(unsigned int platform, unsigned int major, unsigned int minor, unsigned int subminor) {
    if(platform!=2) return 1; // only iOS is queried in this build
    NSOperatingSystemVersion v=NSProcessInfo.processInfo.operatingSystemVersion;
    if(v.majorVersion!=(NSInteger)major) return v.majorVersion>(NSInteger)major;
    if(v.minorVersion!=(NSInteger)minor) return v.minorVersion>(NSInteger)minor;
    return v.patchVersion>=(NSInteger)subminor;
}
