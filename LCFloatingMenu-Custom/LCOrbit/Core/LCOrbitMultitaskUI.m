#import "LCOrbitMultitask.h"
#import "LCOrbitHost.h"
#import "LCOrbitGuestUIKitDiagnostics.h"
#import "LCOrbitStorage.h"
#import "LCOrbitTaskSwitcher.h"
#import <UIKit/UIKit.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <string.h>
#import <math.h>

BOOL OrbitMethodMatches(Class cls, NSString *name, const char *result, NSArray<NSString *> *arguments) {
    Method method=cls?class_getInstanceMethod(cls,NSSelectorFromString(name)):NULL;
    if(!method || method_getNumberOfArguments(method)!=arguments.count+2) return NO;
    char *type=method_copyReturnType(method);
    BOOL matches=type && strcmp(type,result)==0;
    free(type);
    if(!matches) return NO;
    for(NSUInteger index=0;index<arguments.count;index++) {
        type=method_copyArgumentType(method,(unsigned int)index+2);
        matches=type && strcmp(type,arguments[index].UTF8String)==0;
        free(type);
        if(!matches) return NO;
    }
    return YES;
}
// End of Foundation-only ABI guard.

// These declarations describe existing selectors only. No LC classes or Swift
// symbols are linked into the tweak; all entry points are checked at runtime.
@interface NSObject (OrbitWindowSelectors)
- (UIViewController *)appSceneVC;
- (id)delegate;
- (id)presenter;
- (id)scene;
- (NSString *)bundleId;
- (NSString *)dataUUID;
- (UINavigationBar *)navigationBar;
- (UIView *)resizeHandle;
- (UIView *)contentView;
- (NSArray<NSLayoutConstraint *> *)activatedVerticalConstraints;
- (void)setActivatedVerticalConstraints:(NSArray<NSLayoutConstraint *> *)constraints;
- (BOOL)isMaximized;
- (void)setIsMaximized:(BOOL)maximized;
- (CGFloat)scaleRatio;
- (void)setScaleRatio:(CGFloat)scale;
- (void)updateOriginalFrame;
- (void)appSceneVCWillActivateScene:(id)scene;
- (BOOL)isAppRunning;
- (void)updateSettingsWithBlock:(void (^)(id settings))block;
- (void (^)(NSNumber *,NSError *))pidAvailableHandler;
- (UIInterfaceOrientation)interfaceOrientation;
- (NSInteger)deviceOrientation;
- (NSInteger)userInterfaceStyle;
- (void)setInterfaceOrientation:(UIInterfaceOrientation)orientation;
- (void)setDeviceOrientation:(NSInteger)orientation;
- (void)setUserInterfaceStyle:(NSInteger)style;
- (void)setForeground:(BOOL)foreground;
- (void)setFrame:(CGRect)frame;
- (void)setPeripheryInsets:(UIEdgeInsets)insets;
- (void)setSafeAreaInsetsPortrait:(UIEdgeInsets)insets;
- (void)setSafeAreaEdgeInsets:(UIEdgeInsets)insets;
- (CGRect)frame;
- (UIEdgeInsets)peripheryInsets;
- (UIEdgeInsets)safeAreaInsetsPortrait;
- (UIEdgeInsets)safeAreaEdgeInsets;
- (BOOL)statusBarDisabled;
- (void)setStatusBarDisabled:(BOOL)disabled;
- (double)statusBarHeight;
- (void)setStatusBarHeight:(double)height;
- (void)setStatusBarAvoidanceFrame:(CGRect)frame;
- (CGRect)statusBarAvoidanceFrame;
@end

static char SnapshotKey, ConstraintsKey, HostingPlacementKey, ViewportReadyKey;
static char UIKitSyncSignatureKey, UIKitSyncPendingKey;
static Class WindowClass, DockClass;
static IMP OriginalInit, OriginalSetup, OriginalVertical, OriginalFrame;
static IMP OriginalSafeArea, OriginalSettings, OriginalExit, OriginalInitialized;
static IMP OriginalLayout, OriginalShowDock, OriginalShowHidden, OriginalToggleDock;
static IMP OriginalBringToFront;
static IMP OriginalMinimize;
static IMP OriginalPiPStopped;
static IMP OriginalPiPStarting;
static IMP OriginalWindowDidAddSubview;
static char DockVisibilityKey;
static IMP OriginalSceneSettings, OriginalPresenter;
static IMP OriginalFinalSettings;
static IMP OriginalInitialSettings;
static UIViewController *InitialSceneWindow;
static void InstallFinalSceneHook(void);
typedef id (*OrbitInitializer)(id __attribute__((ns_consumed)),SEL,id,id,id,id) __attribute__((ns_returns_retained));

static Class HostClass(NSString *name) {
    return NSClassFromString(name) ?: NSClassFromString([@"LiveContainerSwiftUI." stringByAppendingString:name]);
}
static BOOL Fullscreen(void) { return [LCOrbitMultitask isManagingWindows]; }
static UIViewController *SceneController(UIViewController *window) { return [(id)window appSceneVC]; }
// Scene foreground follows view visibility: hidden guests are
// backgrounded (video resign-pauses, music keeps background audio),
// visible guests are foreground. Every scene settings path applies
// this so a stale native update cannot revive a hidden guest or
// revoke the selected guest.
static BOOL OrbitSceneForeground(UIViewController *window) {
    return !window.view.hidden && window.view.alpha>.01;
}
// PiP and the task overview temporarily own the live Guest surface. Do not
// change its decorated window or scene geometry until the owner restores it.
static BOOL OrbitPiPProtectedWindow(UIViewController *window) {
    if([LCOrbitTaskSwitcher isPresentingWindow:window]) return YES;
    id scene=window?SceneController(window):nil;
    SEL state=NSSelectorFromString(@"shouldIgnoreSceneUpdates");
    return [scene respondsToSelector:state] &&
        ((BOOL(*)(id,SEL))objc_msgSend)(scene,state);
}
static id Dock(void) {
    SEL selector=NSSelectorFromString(@"shared");
    return [DockClass respondsToSelector:selector]?((id(*)(id,SEL))objc_msgSend)(DockClass,selector):nil;
}
static UIViewController *HostingParentController(UIViewController *requested) {
    id dock=Dock();SEL hosting=NSSelectorFromString(@"windowHostingView");
    if(![dock respondsToSelector:hosting]) return requested;
    UIResponder *responder=((id(*)(id,SEL))objc_msgSend)(dock,hosting);
    while(responder) {
        if([responder isKindOfClass:UIViewController.class]) return (UIViewController *)responder;
        responder=responder.nextResponder;
    }
    return requested;
}

@interface LCOrbitHostingPlacement : NSObject
@property(nonatomic,weak) UIView *parent;
@property(nonatomic) NSUInteger index;
@property(nonatomic) CGRect frame;
@property(nonatomic) UIViewAutoresizing autoresizing;
@end
@implementation LCOrbitHostingPlacement @end

// The Guest scene uses complete window dimensions. Its physical viewport must
// cover that same window even when SwiftUI gives the parent a safe-area-sized
// or offset view. A parent's bounds are not window coordinates.
static CGRect FullscreenHostingFrame(UIView *root,UIWindow *host) {
    if(!host || root.window!=host) return CGRectNull;
    return [root convertRect:host.bounds fromView:host];
}

// LC normally attaches this container inside the first SwiftUI subview.
// Mount it above the root content so fullscreen Guests also cover LC's tab bar.
static void PositionHostingView(UIViewController *window,BOOL fullscreen) {
    UIView *hosting=window.view.superview;
    if(![hosting isKindOfClass:HostClass(@"VirtualWindowsHostView")]) return;
    LCOrbitHostingPlacement *placement=objc_getAssociatedObject(hosting,&HostingPlacementKey);
    if(fullscreen) {
        UIView *root=window.parentViewController.view;
        if(!root || root==hosting || [root isDescendantOfView:hosting]) return;
        CGRect bounds=FullscreenHostingFrame(root,root.window);
        if(!isfinite(bounds.size.width) || !isfinite(bounds.size.height) || bounds.size.width<=0 || bounds.size.height<=0) return;
        if(!placement) {
            placement=[LCOrbitHostingPlacement new];placement.parent=hosting.superview;
            placement.index=[hosting.superview.subviews indexOfObjectIdenticalTo:hosting];
            placement.frame=hosting.frame;placement.autoresizing=hosting.autoresizingMask;
            objc_setAssociatedObject(hosting,&HostingPlacementKey,placement,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        if(hosting.superview!=root) [root addSubview:hosting];
        [root bringSubviewToFront:hosting];
        hosting.frame=bounds;
        hosting.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    } else if(placement) {
        UIView *parent=placement.parent;
        if(parent) {
            [parent insertSubview:hosting atIndex:MIN(placement.index,parent.subviews.count)];
            hosting.frame=placement.frame;hosting.autoresizingMask=placement.autoresizing;
        }
        objc_setAssociatedObject(hosting,&HostingPlacementKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}

static void RememberAppearance(UIViewController *window) {
    if(objc_getAssociatedObject(window,&SnapshotKey)) return;
    UIView *view=window.view;
    UINavigationBar *bar=[(id)window navigationBar];
    UIView *handle=[(id)window resizeHandle];
    UIView *content=[(id)SceneController(window) contentView];
    NSDictionary *snapshot=@{@"frame":[NSValue valueWithCGRect:view.frame],
        @"maximized":@([(id)window isMaximized]),@"scale":@([(id)window scaleRatio]),
        @"radius":@(view.layer.cornerRadius),@"border":@(view.layer.borderWidth),
        @"autoresizing":@(view.autoresizingMask),@"hidden":@(view.hidden),
        @"barHidden":@(bar.hidden),@"barAlpha":@(bar.alpha),
        @"handleHidden":@(handle.hidden),@"handleAlpha":@(handle.alpha),
        @"contentTransform":[NSValue valueWithCGAffineTransform:content?content.transform:CGAffineTransformIdentity],
        @"contentSublayer":[NSValue valueWithCATransform3D:content?content.layer.sublayerTransform:CATransform3DIdentity]};
    objc_setAssociatedObject(window,&SnapshotKey,snapshot,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static BOOL OrbitValidFrame(CGRect frame) {
    return isfinite(frame.origin.x) && isfinite(frame.origin.y) &&
        isfinite(frame.size.width) && isfinite(frame.size.height) && frame.size.width>0 && frame.size.height>0;
}
// Legacy storage key and UI API retain the raw switch value. Product policy:
// ON = default physical avoidance (v5); OFF = Guest-owned top safe area (v6).
static BOOL PhysicalTopAvoidanceEnabled(NSString *bundle) {
    if(!bundle.length) return NO;
    id value=[LCOrbitStorage objectForKey:[@"guestOwnTopInset." stringByAppendingString:bundle]
                                 module:@"LCFloatingMenu"];
    return [value isKindOfClass:NSNumber.class] && [value boolValue];
}
static BOOL GuestOwnsTopInset(NSString *bundle) {
    return !PhysicalTopAvoidanceEnabled(bundle);
}
// An opt-in alternative to physical viewport shrinkage. The preference is
// scoped to LC's relative Guest installation path, not CFBundleIdentifier.
static BOOL UIKitTopInsetEnhanced(NSString *bundle) {
    if(!bundle.length || PhysicalTopAvoidanceEnabled(bundle)) return NO;
    id value=[LCOrbitStorage objectForKey:[@"uikitTopInset." stringByAppendingString:bundle]
                                 module:@"LCFloatingMenu"];
    return [value isKindOfClass:NSNumber.class] && [value boolValue];
}
// Keep launch dimensions intact; physical avoidance begins after mounting.
static CGRect GuestViewport(CGRect bounds,UIEdgeInsets safe,BOOL ready) {
    if(!OrbitValidFrame(bounds) || !isfinite(safe.top) || !isfinite(safe.left) ||
       !isfinite(safe.bottom) || !isfinite(safe.right) || safe.top<0 || safe.left<0 ||
       safe.bottom<0 || safe.right<0 || safe.top+safe.bottom>=bounds.size.height ||
       safe.left+safe.right>=bounds.size.width) return CGRectNull;
    if(!ready) return bounds;
    CGRect viewport=CGRectMake(bounds.origin.x+safe.left,bounds.origin.y+safe.top,
        bounds.size.width-safe.left-safe.right,bounds.size.height-safe.top);
    return OrbitValidFrame(viewport)?viewport:CGRectNull;
}
static UIEdgeInsets PortraitInsets(UIEdgeInsets insets, UIInterfaceOrientation orientation) {
    switch(orientation) {
        case UIInterfaceOrientationLandscapeLeft:
            return UIEdgeInsetsMake(insets.left, 0, insets.right > 0 ? insets.right : insets.bottom, 0);
        case UIInterfaceOrientationLandscapeRight:
            return UIEdgeInsetsMake(insets.right, 0, insets.left > 0 ? insets.left : insets.bottom, 0);
        default: return insets;
    }
}
static BOOL OrbitInsetsInViewport(CGRect safeRect,CGRect viewport,UIEdgeInsets *insets) {
    if(!insets || !OrbitValidFrame(viewport) || !OrbitValidFrame(safeRect)) return NO;
    if(!isfinite(CGRectGetMaxX(viewport)) || !isfinite(CGRectGetMaxY(viewport)) ||
       !isfinite(CGRectGetMaxX(safeRect)) || !isfinite(CGRectGetMaxY(safeRect))) return NO;
    CGRect visible=CGRectIntersection(viewport,safeRect);
    if(CGRectIsNull(visible) || CGRectIsEmpty(visible)) return NO;
    *insets=UIEdgeInsetsMake(CGRectGetMinY(visible)-CGRectGetMinY(viewport),
        CGRectGetMinX(visible)-CGRectGetMinX(viewport),
        CGRectGetMaxY(viewport)-CGRectGetMaxY(visible),
        CGRectGetMaxX(viewport)-CGRectGetMaxX(visible));
    return YES;
}
// UIKit can report a transient zero safeAreaInsets while its UIWindow layout
// guide / status bar have already resolved. Only the opt-in UIKit policy uses
// this fallback; the default and old physical mode stay byte-for-byte alike.
static UIEdgeInsets HostUIKitSafeInsets(UIWindow *host) {
    if(!host) return UIEdgeInsetsMake(0,0,0,0);
    UIEdgeInsets safe=host.safeAreaInsets;
    CGRect bounds=host.bounds;
    if(!OrbitValidFrame(bounds)) return safe;
    CGRect guide=host.safeAreaLayoutGuide.layoutFrame;
    if(OrbitValidFrame(guide) && CGRectContainsRect(bounds,guide)) {
        safe.top=MAX(safe.top,CGRectGetMinY(guide)-CGRectGetMinY(bounds));
        safe.left=MAX(safe.left,CGRectGetMinX(guide)-CGRectGetMinX(bounds));
        safe.bottom=MAX(safe.bottom,CGRectGetMaxY(bounds)-CGRectGetMaxY(guide));
        safe.right=MAX(safe.right,CGRectGetMaxX(bounds)-CGRectGetMaxX(guide));
    }
    UIWindowScene *scene=host.windowScene;
    UIStatusBarManager *manager=scene.statusBarManager;
    UIInterfaceOrientation direction=scene.interfaceOrientation;
    // The portrait status bar is a fallback, not an extra additive inset.
    // Do not create a spurious 54pt strip in landscape or immersive UI.
    if(manager && !manager.statusBarHidden &&
       (direction==UIInterfaceOrientationPortrait ||
        direction==UIInterfaceOrientationPortraitUpsideDown)) {
        CGRect bar=[host convertRect:manager.statusBarFrame fromCoordinateSpace:scene.coordinateSpace];
        if(OrbitValidFrame(bar) && CGRectGetMinY(bar)<=CGRectGetMinY(bounds)+1) {
            bar=CGRectIntersection(bar,bounds);
            if(OrbitValidFrame(bar)) safe.top=MAX(safe.top,CGRectGetMaxY(bar)-CGRectGetMinY(bounds));
        }
    }
    return safe;
}
static BOOL HostedSafeArea(UIViewController *window,CGRect frame,
                          UIInterfaceOrientation orientation,UIEdgeInsets *insets) {
    if(!NSThread.isMainThread) return NO;
    UIView *hosting=[(id)SceneController(window) contentView];
    if(![hosting isKindOfClass:UIView.class]) return NO;
    UIView *parent=hosting.superview;
    UIWindow *host=window.view.window ?: window.parentViewController.view.window;
    if(!host || !parent || host.hidden || hosting.hidden || parent.hidden || window.view.hidden ||
       hosting.window!=host || parent.window!=host ||
       host.windowScene.interfaceOrientation!=orientation ||
       !CGAffineTransformIsIdentity(hosting.transform)) return NO;
    CGRect windowSafe=host.safeAreaLayoutGuide.layoutFrame;
    if(!OrbitValidFrame(parent.bounds) || !OrbitValidFrame(windowSafe)) return NO;
    CGRect viewport=hosting.bounds;
    if(!OrbitValidFrame(viewport)) return NO;
    CGSize logical=UIInterfaceOrientationIsLandscape(orientation)?
        CGSizeMake(viewport.size.height,viewport.size.width):viewport.size;
    // Early/native resize passes may still have LC's small viewport. Keep the
    // full-size startup guard until the actual hosting bounds agree with it.
    if(fabs(logical.width-frame.size.width)>.5 ||
       fabs(logical.height-frame.size.height)>.5) return NO;
    // Parent safe areas include host UI/keyboard transitions. Those are not
    // physical screen occlusion for a full-window Guest; use only the window's
    // safe rectangle, converted to the actual hosting viewport coordinates.
    CGRect physicalSafe=[hosting convertRect:windowSafe fromView:host];
    return OrbitInsetsInViewport(physicalSafe,viewport,insets);
}
static BOOL FullscreenGeometry(UIViewController *window,CGRect *frame,UIInterfaceOrientation *orientation,UIEdgeInsets *insets) {
    if(!NSThread.isMainThread) return NO;
    UIWindow *host=window.view.window ?: window.parentViewController.view.window;
    UIWindowScene *scene=host.windowScene;
    CGRect bounds=host.bounds;
    UIInterfaceOrientation direction=scene.interfaceOrientation;
    if(!host || !scene || !OrbitValidFrame(bounds) || direction<UIInterfaceOrientationPortrait ||
       direction>UIInterfaceOrientationLandscapeRight) return NO;
    NSString *bundle=[(id)SceneController(window) bundleId];
    BOOL enhanced=UIKitTopInsetEnhanced(bundle);
    UIEdgeInsets safe=enhanced?HostUIKitSafeInsets(host):host.safeAreaInsets;
    if(!isfinite(safe.top) || !isfinite(safe.left) || !isfinite(safe.bottom) || !isfinite(safe.right) ||
       safe.top<0 || safe.left<0 || safe.bottom<0 || safe.right<0 ||
       safe.top+safe.bottom>bounds.size.height || safe.left+safe.right>bounds.size.width) return NO;
    BOOL ready=InitialSceneWindow!=window && [objc_getAssociatedObject(window,&ViewportReadyKey) boolValue];
    CGRect viewport=GuestViewport(bounds,safe,ready && !GuestOwnsTopInset(bundle));
    if(!OrbitValidFrame(viewport)) return NO;
    *frame=(CGRect){CGPointZero,viewport.size};
    if(UIInterfaceOrientationIsLandscape(direction)) frame->size=CGSizeMake(viewport.size.height,viewport.size.width);
    if(ready) {
        CGRect physicalSafe=CGRectMake(bounds.origin.x+safe.left,bounds.origin.y+safe.top,
            bounds.size.width-safe.left-safe.right,bounds.size.height-safe.top-safe.bottom);
        if(!OrbitInsetsInViewport(physicalSafe,viewport,&safe)) return NO;
    } else if(!enhanced) {
        // UIKit mode prefers the physical UIWindow inset at startup. A stale
        // hosted parent must not erase its top inset before the Guest lays out.
        HostedSafeArea(window,*frame,direction,&safe);
    }
    *orientation=direction;*insets=safe;
    return YES;
}
static void ApplyGeometry(UIViewController *window,id settings,CGRect frame,UIInterfaceOrientation orientation,UIEdgeInsets insets) {
    [settings setInterfaceOrientation:orientation];
    if([settings respondsToSelector:@selector(setDeviceOrientation:)]) {
        NSInteger dev = UIDevice.currentDevice.orientation;
        if(dev == 0) {
            if(orientation == UIInterfaceOrientationLandscapeLeft) dev = 4;
            else if(orientation == UIInterfaceOrientationLandscapeRight) dev = 3;
            else if(orientation == UIInterfaceOrientationPortraitUpsideDown) dev = 2;
            else dev = 1;
        }
        [settings setDeviceOrientation:dev];
    }
    // Decorated LC windows disable the Guest status bar. Fullscreen Guests
    // need normal status-bar layout as well as safe-area insets and host metrics.
    // Landscape is the exception: iOS draws no status bar there, so a portrait-
    // shaped bar copied from the host would land on the right edge as stray
    // battery/signal/time glyphs inside the Guest window.
    BOOL landscape=UIInterfaceOrientationIsLandscape(orientation);
    if([settings respondsToSelector:@selector(setStatusBarDisabled:)]) [settings setStatusBarDisabled:landscape];
    if(landscape) {
        if([settings respondsToSelector:@selector(setStatusBarHeight:)]) [settings setStatusBarHeight:0];
        if([settings respondsToSelector:@selector(setStatusBarAvoidanceFrame:)]) [settings setStatusBarAvoidanceFrame:CGRectZero];
    }
    UIWindow *host=window.view.window ?: window.parentViewController.view.window;
    UIStatusBarManager *manager=host.windowScene.statusBarManager;
    if(manager) {
        CGRect avoidance=CGRectZero;
        CGRect bar=manager.statusBarFrame;
        if(!manager.statusBarHidden && !landscape && OrbitValidFrame(bar)) {
            avoidance=[host convertRect:bar fromCoordinateSpace:host.windowScene.coordinateSpace];
            UIView *hosting=[(id)SceneController(window) contentView];
            if(hosting.window==host && OrbitValidFrame(hosting.bounds) && CGAffineTransformIsIdentity(hosting.transform))
                avoidance=[hosting convertRect:avoidance fromView:host];
            CGRect viewport=UIInterfaceOrientationIsLandscape(orientation)?
                CGRectMake(0,0,frame.size.height,frame.size.width):frame;
            avoidance=CGRectIntersection(avoidance,viewport);
            if(!OrbitValidFrame(avoidance)) avoidance=CGRectZero;
        }
        // Enabling the flag alone leaves LC's zero statusbar geometry intact.
        // Copy real host metrics at the same final boundary as safe-area data.
        if([settings respondsToSelector:@selector(setStatusBarHeight:)]) [settings setStatusBarHeight:CGRectGetHeight(avoidance)];
        if([settings respondsToSelector:@selector(setStatusBarAvoidanceFrame:)]) [settings setStatusBarAvoidanceFrame:avoidance];
    }
    [settings setFrame:frame];
    [settings setPeripheryInsets:insets];
    [settings setSafeAreaInsetsPortrait:PortraitInsets(insets,orientation)];
    if([settings respondsToSelector:@selector(setSafeAreaEdgeInsets:)]) [settings setSafeAreaEdgeInsets:insets];
}
static void ConfigureSafeArea(UIViewController *window,id settings) {
    CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
    if(FullscreenGeometry(window,&frame,&orientation,&insets)) ApplyGeometry(window,settings,frame,orientation,insets);
}

static void LayoutFullscreen(UIViewController *window) {
    if(!NSThread.isMainThread || OrbitPiPProtectedWindow(window)) return;
    UIViewController *scene=SceneController(window);
    if(!window.isViewLoaded || !scene || ![(id)window navigationBar]) return;
    CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
    if(!FullscreenGeometry(window,&frame,&orientation,&insets)) return;
    UIView *view=window.view;
    UIWindow *host=view.window ?: window.parentViewController.view.window;
    UIView *mounted=[(id)scene contentView];
    if(mounted.window==host && host && InitialSceneWindow!=window)
        objc_setAssociatedObject(window,&ViewportReadyKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    CGRect viewport=GuestViewport(host.bounds,host.safeAreaInsets,
        [objc_getAssociatedObject(window,&ViewportReadyKey) boolValue] && !GuestOwnsTopInset([(id)scene bundleId]));
    if(!OrbitValidFrame(viewport)) return;
    // Only take over the hosting container once geometry is valid;
    // moving it to the root front and then bailing covered the host.
    RememberAppearance(window);
    PositionHostingView(window,YES);
    if(view.superview) {
        CGRect physical=[view.superview convertRect:viewport fromView:host];
        if(!OrbitValidFrame(physical)) return;
        if(!CGRectEqualToRect(view.frame,physical)) view.frame=physical;
    }
    view.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    view.layer.cornerRadius=0;
    view.layer.borderWidth=0;
    [(id)window setIsMaximized:YES];
    [(id)window setScaleRatio:1];
    [(id)scene setScaleRatio:1];
    UIView *content=[(id)scene contentView];
    content.transform=CGAffineTransformIdentity;
    content.layer.sublayerTransform=CATransform3DIdentity;
    UINavigationBar *bar=[(id)window navigationBar];
    bar.hidden=YES;bar.alpha=0;
    UIView *handle=[(id)window resizeHandle];
    handle.hidden=YES;handle.alpha=0;
    if(!objc_getAssociatedObject(window,&ConstraintsKey)) {
        [NSLayoutConstraint deactivateConstraints:[(id)window activatedVerticalConstraints]?:@[]];
        NSArray *constraints=@[
            [scene.view.topAnchor constraintEqualToAnchor:view.topAnchor],
            [scene.view.bottomAnchor constraintEqualToAnchor:view.bottomAnchor],
            [bar.heightAnchor constraintEqualToConstant:0]];
        [(id)window setActivatedVerticalConstraints:constraints];
        [NSLayoutConstraint activateConstraints:constraints];
        objc_setAssociatedObject(window,&ConstraintsKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}
static NSString *UIKitGeometrySignature(UIViewController *window) {
    if(!NSThread.isMainThread || !Fullscreen() || OrbitPiPProtectedWindow(window)) return nil;
    UIViewController *scene=SceneController(window);
    if(!UIKitTopInsetEnhanced([(id)scene bundleId]) ||
       ![objc_getAssociatedObject(window,&ViewportReadyKey) boolValue]) return nil;
    UIWindow *host=window.view.window ?: window.parentViewController.view.window;
    if(!host || window.view.hidden || !window.view.window) return nil;
    CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
    if(!FullscreenGeometry(window,&frame,&orientation,&insets)) return nil;
    UIStatusBarManager *bar=host.windowScene.statusBarManager;
    // Include status-bar geometry because UIKit may resolve it independently
    // from the ordinary safeAreaInsets callback.
    return [NSString stringWithFormat:@"host=%p frame=%@ orientation=%ld insets=%@ status=%@ hidden=%d",
        host,NSStringFromCGRect(frame),(long)orientation,NSStringFromUIEdgeInsets(insets),
        NSStringFromCGRect(bar?bar.statusBarFrame:CGRectZero),bar?bar.statusBarHidden:YES];
}
static void UpdateScene(UIViewController *window,id baseSettings) {
    if(!NSThread.isMainThread || OrbitPiPProtectedWindow(window)) return;
    LayoutFullscreen(window);
    [window.view layoutIfNeeded];
    CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
    if(!FullscreenGeometry(window,&frame,&orientation,&insets)) return;
    UIViewController *scene=SceneController(window);
    if(!scene) return;
    // Remember only the resolved UIKit experiment geometry. A later host safe
    // area change can then be resent once without spinning on layout callbacks.
    if(UIKitTopInsetEnhanced([(id)scene bundleId]) &&
       [objc_getAssociatedObject(window,&ViewportReadyKey) boolValue])
        objc_setAssociatedObject(window,&UIKitSyncSignatureKey,
            UIKitGeometrySignature(window),OBJC_ASSOCIATION_COPY_NONATOMIC);
    __weak UIViewController *weakWindow=window;
    [(id)scene updateSettingsWithBlock:^(id settings) {
        UIViewController *strongWindow=weakWindow;
        if(!strongWindow) return;
        if(baseSettings) {
            [settings setUserInterfaceStyle:[baseSettings userInterfaceStyle]];
            [settings setDeviceOrientation:[baseSettings deviceOrientation]];
            // Follow the host scene even when a guest requests another size.
        } else {
            [settings setDeviceOrientation:UIDevice.currentDevice.orientation];
        }
        // Layout passes also run for hidden background guests; forcing
        // foreground there resurrected their playback on the host page.
        [settings setForeground:OrbitSceneForeground(strongWindow)];
        ApplyGeometry(strongWindow,settings,frame,orientation,insets);
    }];
}
// A one-way, per-App experiment: only resend after the resolved host geometry
// actually changes. Never move the physical Guest window or synthesize insets.
static void UIKitResyncIfChanged(UIViewController *window,NSString *trigger) {
    NSString *signature=UIKitGeometrySignature(window);
    if(!signature) return;
    NSString *previous=objc_getAssociatedObject(window,&UIKitSyncSignatureKey);
    if([previous isEqualToString:signature]) return;
    UIViewController *scene=SceneController(window);
    // UpdateScene caches the new signature before touching the FBScene. If the
    // remote update itself causes another UIKit layout pass it cannot loop.
    UpdateScene(window,nil);
}
static void UIKitScheduleGeometryProbe(UIViewController *window,NSTimeInterval delay,NSString *trigger) {
    if(!NSThread.isMainThread || !Fullscreen() || OrbitPiPProtectedWindow(window) ||
       !UIKitTopInsetEnhanced([(id)SceneController(window) bundleId])) return;
    if(delay<=0 && objc_getAssociatedObject(window,&UIKitSyncPendingKey)) return;
    if(delay<=0) objc_setAssociatedObject(window,&UIKitSyncPendingKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    __weak UIViewController *weakWindow=window;
    void (^probe)(void)=^{
        UIViewController *strongWindow=weakWindow;
        if(!strongWindow) return;
        if(delay<=0) objc_setAssociatedObject(strongWindow,&UIKitSyncPendingKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UIKitResyncIfChanged(strongWindow,trigger);
    };
    if(delay<=0) dispatch_async(dispatch_get_main_queue(),probe);
    else dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(delay*NSEC_PER_SEC)),
                        dispatch_get_main_queue(),probe);
}
static void SceneSettings(id scene,SEL selector,void (^block)(id)) {
    UIViewController *window=[scene delegate];
    if(!NSThread.isMainThread || !Fullscreen() || ![window isKindOfClass:WindowClass] || OrbitPiPProtectedWindow(window)) {
        ((void(*)(id,SEL,id))OriginalSceneSettings)(scene,selector,block);return;
    }
    // LC's queued resize blocks bypass the decorated-controller delegate.
    // Preserve the caller even while UIKit is changing/attaching the window.
    ((void(*)(id,SEL,id))OriginalSceneSettings)(scene,selector,^(id settings) {
        if(block) block(settings);
        // Symmetric grant: hidden guests are forced background AND
        // visible guests forced foreground. A stale native update
        // landing after selection otherwise revoked the picked
        // guest's foreground/playback permission (scene stayed
        // background, video never resumed).
        if([settings respondsToSelector:@selector(setForeground:)])
            [settings setForeground:OrbitSceneForeground(window)];
        CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
        if(FullscreenGeometry(window,&frame,&orientation,&insets))
            ApplyGeometry(window,settings,frame,orientation,insets);
    });
}
static void FinalSceneSettings(id remote,SEL selector,void (^block)(id,id)) {
    if(!NSThread.isMainThread) {
        ((void(*)(id,SEL,id))OriginalFinalSettings)(remote,selector,block);return;
    }
    UIViewController *window=nil;
    if(Fullscreen()) for(UIViewController *candidate in [LCOrbitMultitask windows]) {
        id presenter=[(id)SceneController(candidate) presenter];
        if([presenter scene]==remote) {window=candidate;break;}
    }
    if(!window || OrbitPiPProtectedWindow(window)) {
        ((void(*)(id,SEL,id))OriginalFinalSettings)(remote,selector,block);return;
    }
    // The native block can update the actual hosted view. Measure after it,
    // without forcing a recursive UIKit layout inside the remote transaction.
    ((void(*)(id,SEL,id))OriginalFinalSettings)(remote,selector,^(id settings,id context) {
        if(block) block(settings,context);
        // Symmetric grant: hidden guests are forced background AND
        // visible guests forced foreground. A stale native update
        // landing after selection otherwise revoked the picked
        // guest's foreground/playback permission (scene stayed
        // background, video never resumed).
        if([settings respondsToSelector:@selector(setForeground:)])
            [settings setForeground:OrbitSceneForeground(window)];
        CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
        if(FullscreenGeometry(window,&frame,&orientation,&insets))
            ApplyGeometry(window,settings,frame,orientation,insets);
    });
}
static void InitialSceneSettings(id parameters,SEL selector,void (^block)(id)) {
    UIViewController *window=NSThread.isMainThread && Fullscreen()?InitialSceneWindow:nil;
    if(!window || OrbitPiPProtectedWindow(window)) {
        ((void(*)(id,SEL,id))OriginalInitialSettings)(parameters,selector,block);return;
    }
    // Correct configuration before this settings block returns. The modern
    // hosting constructor may already have created a remote scene at this point.
    ((void(*)(id,SEL,id))OriginalInitialSettings)(parameters,selector,^(id settings) {
        if(block) block(settings);
        CGRect frame;UIInterfaceOrientation orientation;UIEdgeInsets insets;
        if(FullscreenGeometry(window,&frame,&orientation,&insets))
            ApplyGeometry(window,settings,frame,orientation,insets);
    });
}
static void PresenterReady(id scene,SEL selector) {
    if(!NSThread.isMainThread) {
        ((void(*)(id,SEL))OriginalPresenter)(scene,selector);return;
    }
    InstallFinalSceneHook();
    UIViewController *window=[scene delegate];
    BOOL managed=Fullscreen() && [window isKindOfClass:WindowClass] &&
        !OrbitPiPProtectedWindow(window);
    UIViewController *previous=InitialSceneWindow;
    if(managed) {
        objc_setAssociatedObject(window,&ViewportReadyKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        LayoutFullscreen(window);
        [window.view layoutIfNeeded];
    }
    InitialSceneWindow=managed?window:nil;
    @try {
        ((void(*)(id,SEL))OriginalPresenter)(scene,selector);
    } @finally {
        InitialSceneWindow=previous;
    }
    if(managed) {
        objc_setAssociatedObject(window,&ViewportReadyKey,@YES,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        [window.view layoutIfNeeded];
        UpdateScene(window,nil);
        // On iOS 27 the host UIWindow may resolve its Dynamic Island safe
        // area after FBScene's first configure/activation transaction. Only
        // the explicit per-App UIKit experiment runs these bounded checks.
        UIKitScheduleGeometryProbe(window,.2,@"presenter+0.2s");
        UIKitScheduleGeometryProbe(window,.8,@"presenter+0.8s");
        UIKitScheduleGeometryProbe(window,2.0,@"presenter+2.0s");
    }
    Class automatic=NSClassFromString(@"LCOrbitAutomaticPiP");
    SEL refresh=NSSelectorFromString(@"refresh");
    if([automatic respondsToSelector:refresh]) ((void(*)(id,SEL))objc_msgSend)(automatic,refresh);
}

static void RestoreAppearance(UIViewController *window) {
    if(OrbitPiPProtectedWindow(window)) return;
    NSDictionary *snapshot=objc_getAssociatedObject(window,&SnapshotKey);
    if(!snapshot) return;
    objc_setAssociatedObject(window,&ViewportReadyKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window,&UIKitSyncSignatureKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window,&UIKitSyncPendingKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    PositionHostingView(window,NO);
    [NSLayoutConstraint deactivateConstraints:[(id)window activatedVerticalConstraints]?:@[]];
    [(id)window setActivatedVerticalConstraints:@[]];
    objc_setAssociatedObject(window,&ConstraintsKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    window.view.frame=[snapshot[@"frame"] CGRectValue];
    window.view.autoresizingMask=[snapshot[@"autoresizing"] unsignedIntegerValue];
    window.view.layer.cornerRadius=[snapshot[@"radius"] doubleValue];
    window.view.layer.borderWidth=[snapshot[@"border"] doubleValue];
    // Snapshot may predate activation (captured while backgrounded):
    // restoring its hidden=YES hid the foreground guest on mode-off.
    BOOL currentlyVisible=!window.view.hidden&&window.view.alpha>.01;
    window.view.hidden=currentlyVisible?NO:[snapshot[@"hidden"] boolValue];
    window.view.alpha=1;
    [(id)window setIsMaximized:[snapshot[@"maximized"] boolValue]];
    CGFloat scale=[snapshot[@"scale"] doubleValue];
    [(id)window setScaleRatio:scale];
    [(id)SceneController(window) setScaleRatio:scale];
    UIView *content=[(id)SceneController(window) contentView];
    content.transform=[snapshot[@"contentTransform"] CGAffineTransformValue];
    content.layer.sublayerTransform=[snapshot[@"contentSublayer"] CATransform3DValue];
    UINavigationBar *bar=[(id)window navigationBar];
    bar.hidden=[snapshot[@"barHidden"] boolValue];bar.alpha=[snapshot[@"barAlpha"] doubleValue];
    UIView *handle=[(id)window resizeHandle];
    handle.hidden=[snapshot[@"handleHidden"] boolValue];handle.alpha=[snapshot[@"handleAlpha"] doubleValue];
    objc_setAssociatedObject(window,&SnapshotKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    // Fullscreen setup made LC skip its non-maximized geometry snapshot.
    // Rebuild it before native resizing/rotation can use the saved frame.
    [(id)window updateOriginalFrame];
    ((void(*)(id,SEL))OriginalVertical)(window,NSSelectorFromString(@"updateVerticalConstraints"));
    [window.view layoutIfNeeded];
    // This controller returns to LC's decorated (non-native-window) path,
    // whose original AppScene initialization disables the Guest status bar.
    [(id)SceneController(window) updateSettingsWithBlock:^(id settings) {
        if(!window.view.hidden && [settings respondsToSelector:@selector(setForeground:)])
            [settings setForeground:YES];
        if([settings respondsToSelector:@selector(setStatusBarDisabled:)]) [settings setStatusBarDisabled:YES];
        if([settings respondsToSelector:@selector(setStatusBarHeight:)]) [settings setStatusBarHeight:0];
        if([settings respondsToSelector:@selector(setStatusBarAvoidanceFrame:)]) [settings setStatusBarAvoidanceFrame:CGRectZero];
    }];
    [(id)window appSceneVCWillActivateScene:SceneController(window)];
}

// Native-equivalent scene state: a hidden guest must leave the
// foreground, or it never resigns active and video keeps playing on
// the host page. Activating returns it to foreground (UpdateScene
// also does). PiP/deck-protected windows never reach SetVisible.
static void SetSceneForeground(UIViewController *window,BOOL foreground) {
    if(!window || !Fullscreen()) return;
    id scene=SceneController(window);
    SEL running=NSSelectorFromString(@"isAppRunning");
    if(![scene respondsToSelector:running] ||
       !((BOOL(*)(id,SEL))objc_msgSend)(scene,running)) return;
    if(![scene respondsToSelector:@selector(updateSettingsWithBlock:)]) return;
    [(id)scene updateSettingsWithBlock:^(id settings) {
        if([settings respondsToSelector:@selector(setForeground:)])
            [settings setForeground:foreground];
    }];
}
// Card-content cache: a background guest's live remote surface
// renders blank white in the deck (scene backgrounded), so capture
// a usable snapshot while the guest is still visible, right before
// hiding it. The deck shows this cached poster instead of the
// blank live surface; no scene is woken, playback state untouched.
static BOOL CardPosterUsable(UIImage *image) {
    CGImageRef cg=image.CGImage;
    if(!cg) return NO;
    enum { W=24,H=48 };
    unsigned char px[W*H*4]={0};
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(px,W,H,8,W*4,space,kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if(!ctx) return NO;
    CGContextDrawImage(ctx,CGRectMake(0,0,W,H),cg);
    CGContextRelease(ctx);
    double alpha=0,mean=0,var=0;int n=W*H,away=0;
    for(int i=0;i<n;i++){alpha+=px[i*4+3];mean+=(px[i*4]+px[i*4+1]+px[i*4+2])/3.0;}
    alpha/=n;mean/=n;
    for(int i=0;i<n;i++){double v=(px[i*4]+px[i*4+1]+px[i*4+2])/3.0-mean;var+=v*v;if(fabs(v)>24)away++;}
    var/=n;
    return alpha>200&&var>40&&away>n/33;
}
// Freeze the visible guest surface into a retained image, the
// native card texture. A snapshot VIEW of a remote layer-host
// goes transparent once the guest scene backgrounds (its
// compositor content disconnects), so storing the view itself
// produced grey card + centre icon while counting as content.
// Try each capture route the render server offers for remote
// content; the strict usable check rejects blank results, so a
// failed route never replaces real content.
static UIImage *FreezeCardPoster(UIView *view) {
    if(!view||CGRectIsEmpty(view.bounds)) return nil;
    CGFloat scale=MIN(1.5,390.0/MAX(1,view.bounds.size.width));
    UIGraphicsImageRendererFormat *format=[UIGraphicsImageRendererFormat defaultFormat];
    format.scale=scale;format.opaque=YES;
    UIGraphicsImageRenderer *renderer=[[UIGraphicsImageRenderer alloc] initWithSize:view.bounds.size format:format];
    // Route 1: snapshot view drawn after screen updates commit.
    UIView *snapshot=[view snapshotViewAfterScreenUpdates:YES];
    if(snapshot) {
        __block BOOL drew=NO;
        UIImage *image=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
            drew=[snapshot drawViewHierarchyInRect:view.bounds afterScreenUpdates:YES];
        }];
        if(drew&&CardPosterUsable(image)) return image;
    }
    // Route 2: layer tree rendered directly; CALayerHost content
    // is composited by the render server into the context even
    // though hierarchy drawing only sees the hosting background.
    {
        UIImage *image=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
            [view.layer renderInContext:context.CGContext];
        }];
        if(CardPosterUsable(image)) return image;
    }
    // Route 3: hierarchy draw after screen updates.
    {
        __block BOOL drew=NO;
        UIImage *image=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
            drew=[view drawViewHierarchyInRect:view.bounds afterScreenUpdates:YES];
        }];
        if(drew&&CardPosterUsable(image)) return image;
    }
    return nil;
}
static void CaptureCardPoster(UIViewController *window) {
    UIView *view=window.view;
    if(!view||view.hidden||view.alpha<=.01||CGRectIsEmpty(view.bounds)) return;
    UIImage *image=FreezeCardPoster(view);
    if(image) {
        objc_setAssociatedObject(window,@selector(orbit_cardPoster),image,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        return;
    }
    // Freeze failed (remote layer-host pixels cannot be drawn
    // into an image). Keep an existing frozen image; otherwise
    // retain the snapshot VIEW itself, captured now while the
    // guest is still visible: the render server composites its
    // remote content inside the card, which is the native card
    // texture. Dropping it left the deck on the background
    // guest's live surface, which renders blank WHITE.
    id existing=objc_getAssociatedObject(window,@selector(orbit_cardPoster));
    if([existing isKindOfClass:UIImage.class]) return;
    UIView *snapshot=[view snapshotViewAfterScreenUpdates:NO];
    if(!snapshot) return;
    snapshot.userInteractionEnabled=NO;
    snapshot.clipsToBounds=YES;
    snapshot.hidden=NO;
    snapshot.alpha=1;
    objc_setAssociatedObject(snapshot,@selector(orbit_cardPosterSize),
        [NSValue valueWithCGSize:view.bounds.size],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window,@selector(orbit_cardPoster),snapshot,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static void SetVisible(UIViewController *window,SEL selector,BOOL visible) {
    if(OrbitPiPProtectedWindow(window)) return;
    if(!visible) CaptureCardPoster(window);
    [window.view.layer removeAllAnimations];
    window.view.transform=CGAffineTransformIdentity;
    window.view.alpha=visible?1:0;
    window.view.hidden=!visible;
    SetSceneForeground(window,visible);
    if(visible) {
        // Leaf-only unhide left a hidden hosting branch / scene
        // content over the host: app "opened" but grey/invisible.
        for(UIView *ancestor=window.view.superview;ancestor&&![ancestor isKindOfClass:UIWindow.class];ancestor=ancestor.superview) {
            ancestor.hidden=NO;
            if(ancestor.alpha<1)ancestor.alpha=1;
        }
        UIViewController *scene=SceneController(window);
        UIView *content=[(id)scene contentView];
        for(UIView *view in @[scene.view?:[NSNull null],content?:[NSNull null]]) {
            if(![view isKindOfClass:UIView.class])continue;
            view.hidden=NO;
            if(view.alpha<1)view.alpha=1;
        }
    }
}
static void NotifyReactivatedGuest(UIViewController *window) {
    if(!Fullscreen() || !window || OrbitPiPProtectedWindow(window)) return;
    id scene=SceneController(window);
    NSString *bundle=[scene bundleId];
    NSString *container=[scene dataUUID];
    if(![bundle isEqualToString:@"com.bd.iphone.super.app"] ||
       !UIKitTopInsetEnhanced(bundle) || !container.length) return;
    // Activation changes the host's remote scene, not necessarily the Guest's
    // UIApplication state. Wake the correct LiveProcess after that transaction.
    [LCOrbitGuestUIKitDiagnostics notifyGuestActivatedBundle:bundle container:container];
}
static void Activate(UIViewController *window,SEL selector) {
    // Explicit activation must foreground even if config was just
    // toggled off; early-return left the deck dismissed over grey.
    if(!window || OrbitPiPProtectedWindow(window)) return;
    BOOL shown=NO;
    if(Fullscreen()) for(UIViewController *other in [LCOrbitMultitask windows]) {
        SetVisible(other,selector,other==window);
        if(other==window) shown=YES;
    }
    if(!shown) SetVisible(window,selector,YES);
    [window.view.superview bringSubviewToFront:window.view];
    [LCOrbitMultitask didActivateWindow:window];
    if(Fullscreen()) {
        UpdateScene(window,nil);
        NotifyReactivatedGuest(window);
    }
}
static id InitWindow(id __attribute__((ns_consumed)) self,SEL selector,NSString *name,NSString *bundle,NSString *container,UIViewController *root) __attribute__((ns_returns_retained));
static id InitWindow(id __attribute__((ns_consumed)) self,SEL selector,NSString *name,NSString *bundle,NSString *container,UIViewController *root) {
    // LCUtils reads keyWindow, which can temporarily be the floating menu's
    // alert/settings window. LC adds the child view to its existing hosting
    // container first, so containment must use that container's actual owner.
    root=HostingParentController(root);
    UIViewController *window=((OrbitInitializer)OriginalInit)(self,selector,name,bundle,container,root);
    if(window) {
        InstallFinalSceneHook();
        [LCOrbitMultitask recordWindow:window bundle:bundle container:container];
        if(Fullscreen()) Activate(window,NSSelectorFromString(@"orbit_activate"));
        else if([LCOrbitMultitask isEnabled]) [LCOrbitMultitask didActivateWindow:window];
    }
    return window;
}
static void Setup(UIViewController *window,SEL selector) {
    ((void(*)(id,SEL))OriginalSetup)(window,selector);
    if(Fullscreen()) LayoutFullscreen(window);
}
static void Vertical(UIViewController *window,SEL selector) {
    if(!NSThread.isMainThread || !Fullscreen()) { ((void(*)(id,SEL))OriginalVertical)(window,selector);return; }
    LayoutFullscreen(window);
    UpdateScene(window,nil);
}
static void Frame(UIViewController *window,SEL selector,id settings) {
    if(!NSThread.isMainThread || !Fullscreen() || OrbitPiPProtectedWindow(window)) { ((void(*)(id,SEL,id))OriginalFrame)(window,selector,settings);return; }
    LayoutFullscreen(window);ConfigureSafeArea(window,settings);
}
static UIEdgeInsets SafeArea(UIViewController *window,SEL selector,id settings) {
    if(!NSThread.isMainThread || !Fullscreen() || OrbitPiPProtectedWindow(window)) return ((UIEdgeInsets(*)(id,SEL,id))OriginalSafeArea)(window,selector,settings);
    ConfigureSafeArea(window,settings);
    return UIEdgeInsetsZero;
}
static void Settings(UIViewController *window,SEL selector,id scene,id settings,id context,uint32_t actionType) {
    if(!NSThread.isMainThread || !Fullscreen()) {
        ((void(*)(id,SEL,id,id,id,uint32_t))OriginalSettings)(window,selector,scene,settings,context,actionType);
        return;
    }
    UpdateScene(window,settings);
}
static void Layout(UIViewController *window,SEL selector) {
    ((void(*)(id,SEL))OriginalLayout)(window,selector);
    if(Fullscreen()) {
        LayoutFullscreen(window);
        // Never push FBScene settings synchronously from UIKit's layout pass.
        UIKitScheduleGeometryProbe(window,0,@"host-layout");
    }
}
static void Exited(UIViewController *window,SEL selector,id scene) {
    if([LCOrbitTaskSwitcher isPresentingWindow:window]) [LCOrbitTaskSwitcher dismiss];
    BOOL managed=Fullscreen();
    ((void(*)(id,SEL,id))OriginalExit)(window,selector,scene);
    if(![(id)scene isAppRunning]) {
        [LCOrbitMultitask forgetWindow:window];
        if(managed) {
            SetVisible(window,selector,NO);
            NSString *container=[(id)scene dataUUID];
            SEL remove=NSSelectorFromString(@"removeRunningApp:");
            id dock=Dock();
            if(container.length && [dock respondsToSelector:remove])
                ((void(*)(id,SEL,id))objc_msgSend)(dock,remove,container);
            [window.view removeFromSuperview];
            [window willMoveToParentViewController:nil];
            [window removeFromParentViewController];
        }
    }
}
static void Initialized(UIViewController *window,SEL selector,id scene,NSError *error) {
    ((void(*)(id,SEL,id,id))OriginalInitialized)(window,selector,scene,error);
    if(error && Fullscreen()) {
        // LC forwards successful PIDs but not failures. Defer until LCUtils has
        // assigned its completion block after the decorated initializer returns.
        dispatch_async(dispatch_get_main_queue(),^{
            void (^completion)(NSNumber *,NSError *)=[(id)window pidAvailableHandler];
            if(completion) completion(nil,error);
        });
    }
}
// Native LC Swift calls showDock() directly from its own task registration.
// Those calls can bypass ObjC IMP replacement, and dispatch later. We only
// suppress the actual SwiftUI dock view, never the task manager or scene host.
static BOOL BeadMenu(void) {
    return Fullscreen() && ![LCOrbitMultitask usesSystemMenu];
}
static BOOL OrbitDockShouldSuppress(BOOL bead,NSString *name,BOOL rootView) {
    if(!bead || rootView || ![name isKindOfClass:NSString.class]) return NO;
    return [name rangeOfString:@"HostingView"].location!=NSNotFound &&
           [name rangeOfString:@"AnyView"].location!=NSNotFound;
}
// Host-panel exemption: a narrow/bottom HostingView<AnyView> is not
// always the native Dock -- a host settings/search panel or a
// windowed guest can match the same geometry, and hiding it leaves
// a dead/grey page. The Dock rail contains only icons/buttons, so a
// subtree with text input, sliders or switches, a first responder,
// or the root view itself is host content, never the Dock.
static BOOL IsHostPanelSurface(UIView *view,UIWindow *window) {
    UIView *root=window.rootViewController.view;
    if(root && root!=view && [root isDescendantOfView:view]) return YES;
    NSMutableArray<UIView *> *stack=[NSMutableArray arrayWithObject:view];
    NSUInteger visited=0;
    while(stack.count) {
        UIView *current=stack.lastObject;[stack removeLastObject];
        if(++visited>2000) return YES; // far larger than a dock rail
        if(current.isFirstResponder ||
           [current isKindOfClass:UITextField.class] ||
           [current isKindOfClass:UITextView.class] ||
           [current isKindOfClass:UISlider.class] ||
           [current isKindOfClass:UISwitch.class]) return YES;
        [stack addObjectsFromArray:current.subviews];
    }
    return NO;
}
static BOOL IsNativeDockSurface(UIView *view,UIWindow *window) {
    if(!view || !window || view.superview!=window ||
       !OrbitDockShouldSuppress(YES,NSStringFromClass(view.class),view==window.rootViewController.view))
        return NO;
    // The native Dock is a narrow edge strip (default width 90,
    // collapsed button <=80). A full-screen HostingView<AnyView> is
    // host content: hiding it leaves the window's placeholder
    // background as a uniform gray screen with no tab bar.
    CGRect f=view.frame,b=window.bounds;
    if(f.size.width<=0 || f.size.height<=0 || b.size.width<=0 || b.size.height<=0) return NO;
    // Side strip (collapsed button or expanded rail) or a bottom bar.
    // Edge proximity keeps a narrow host panel in the middle of the
    // screen from being mistaken for the native Dock, while the wider
    // limits cover landscape / larger collapsed frames that previously
    // slipped through and popped out occasionally.
    BOOL sideStrip=f.size.width<=180 && f.size.width<b.size.width*.45 &&
        f.size.height<b.size.height*.98 &&
        (CGRectGetMinX(f)<=28 || CGRectGetMaxX(f)>=b.size.width-28);
    BOOL bottomBar=f.size.height<=150 && f.size.height<b.size.height*.3 &&
        f.size.width<b.size.width*.95 && CGRectGetMaxY(f)>=b.size.height-28;
    if(!sideStrip && !bottomBar) return NO;
    // Host-panel subtree walk last: a full-screen hosting view
    // fails geometry above and never pays the up-to-2000-node
    // traversal. Pure predicate reorder, same result per view.
    return !IsHostPanelSurface(view,window);
}
static void ApplyDockSurfaceVisibility(UIView *view,BOOL suppress) {
    if(!view) return;
    NSArray *saved=objc_getAssociatedObject(view,&DockVisibilityKey);
    if(suppress) {
        if(!saved) objc_setAssociatedObject(view,&DockVisibilityKey,
            @[@(view.hidden),@(view.userInteractionEnabled)],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        view.hidden=YES;view.userInteractionEnabled=NO;
    } else if(saved) {
        view.hidden=[saved[0] boolValue];view.userInteractionEnabled=[saved[1] boolValue];
        objc_setAssociatedObject(view,&DockVisibilityKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}
static BOOL IsNativeDockCandidate(UIView *view,UIWindow *window) {
    // Class match only, geometry may not be settled yet when SwiftUI
    // first adds the surface (frame zero / mid-animation). Candidates
    // only trigger a re-check; hiding still requires IsNativeDockSurface.
    return view && window && view.superview==window &&
       OrbitDockShouldSuppress(YES,NSStringFromClass(view.class),view==window.rootViewController.view);
}
static void SyncNativeDockSurface(void) {
    if(![LCOrbitHost isHostUI] || !DockClass) return;
    BOOL bead=BeadMenu();
    // Scan every surface on every sync: LC can replace its Dock view or
    // add a second one, and a single cached surface left the new one
    // visible (native plugin occasionally popping out). Views we hid
    // that no longer match (frame became full-screen host content) are
    // restored, so this cannot leave a gray screen / missing tab bar.
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(![scene isKindOfClass:UIWindowScene.class]) continue;
        for(UIWindow *window in ((UIWindowScene *)scene).windows) {
            if(window.windowLevel!=UIWindowLevelNormal) continue;
            for(UIView *view in [window.subviews copy]) {
                if(IsNativeDockSurface(view,window)) {
                    ApplyDockSurfaceVisibility(view,bead);
                } else if(bead && IsNativeDockCandidate(view,window) &&
                          !IsHostPanelSurface(view,window) &&
                          (view.frame.size.width<=0 || view.frame.size.height<=0 ||
                           (view.frame.size.width<=180 &&
                            (CGRectGetMinX(view.frame)<=28 ||
                             CGRectGetMaxX(view.frame)>=window.bounds.size.width-28 ||
                             CGRectGetMaxY(view.frame)>=window.bounds.size.height-28)))) {
                    // Provisional hide while SwiftUI is still sizing /
                    // animating the surface in: waiting for the final
                    // frame is exactly when the blue button flashed
                    // visible. If it settles into full-screen host
                    // content, the scheduled re-checks restore it.
                    ApplyDockSurfaceVisibility(view,YES);
                } else if(objc_getAssociatedObject(view,&DockVisibilityKey)) {
                    ApplyDockSurfaceVisibility(view,NO);
                }
            }
        }
    }
}
static NSUInteger NativeDockSyncGeneration=0;
static void ScheduleNativeDockSync(void) {
    // Native showDock is deferred and animated: the surface may be added
    // after our hook runs, or start with an unsettled frame that fails
    // the geometry check. Re-check a few times over the animation so it
    // is hidden as soon as it settles, instead of staying visible.
    NSUInteger generation=++NativeDockSyncGeneration;
    // Longer tail: a provisionally hidden host surface that only
    // settles to full-screen after >1.2s (slow return from guest /
    // background) otherwise stayed hidden -- uniform grey host page
    // with no tab bar and no way back. Late re-checks restore it;
    // a real Dock strip still matches and stays suppressed.
    for(NSNumber *delay in @[@.05,@.15,@.35,@.7,@1.2,@2.0,@3.5]) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(delay.doubleValue*NSEC_PER_SEC)),
                       dispatch_get_main_queue(),^{
            if(generation==NativeDockSyncGeneration) SyncNativeDockSurface();
        });
    }
}
static void WindowDidAddSubview(UIWindow *window,SEL selector,UIView *subview) {
    ((void(*)(id,SEL,id))OriginalWindowDidAddSubview)(window,selector,subview);
    if([LCOrbitHost isHostUI] && IsNativeDockCandidate(subview,window)) {
        SyncNativeDockSurface();
        ScheduleNativeDockSync();
    }
}
static void ShowDock(id dock,SEL selector) {
    if(BeadMenu()) {
        // Task registration should not open another menu or show LC's Dock.
        SyncNativeDockSurface();
        ScheduleNativeDockSync();
    } else ((void(*)(id,SEL))OriginalShowDock)(dock,selector);
}
static void ShowHidden(id dock,SEL selector) {
    if(BeadMenu()) [LCOrbitMultitask requestMenu];
    else ((void(*)(id,SEL))OriginalShowHidden)(dock,selector);
}
static void ToggleDock(id dock,SEL selector) {
    if(BeadMenu()) [LCOrbitMultitask requestMenu];
    else ((void(*)(id,SEL))OriginalToggleDock)(dock,selector);
}
static void HostingBringToFront(UIView *hosting,SEL selector,UIView *view) {
    ((void(*)(id,SEL,id))OriginalBringToFront)(hosting,selector,view);
    if(![LCOrbitMultitask isEnabled]) return;
    // LC's Swift Dock reorders the task view directly, bypassing orbit_activate.
    NSArray *windows=[LCOrbitMultitask windows]; // one snapshot, not two
    for(UIViewController *window in windows) {
        if(window.view!=view) continue;
        if(OrbitPiPProtectedWindow(window)) break;
        if(Fullscreen()) for(UIViewController *other in windows)
            SetVisible(other,selector,other==window);
        [LCOrbitMultitask didActivateWindow:window];
        if(Fullscreen()) {
            UpdateScene(window,nil);
            NotifyReactivatedGuest(window);
        }
        break;
    }
}
static void Minimize(UIViewController *window,SEL selector) {
    ((void(*)(id,SEL))OriginalMinimize)(window,selector);
    if([LCOrbitMultitask isEnabled]) [LCOrbitMultitask didHideWindow:window];
}

static void Replace(Class cls,NSString *name,IMP replacement,IMP *original) {
    SEL selector=NSSelectorFromString(name);
    Method method=class_getInstanceMethod(cls,selector);
    *original=method_getImplementation(method);
    class_replaceMethod(cls,selector,replacement,method_getTypeEncoding(method));
}
static void InstallFinalSceneHook(void) {
    if(OriginalFinalSettings) return;
    Class cls=HostClass(@"FBScene");
    // UIKitFixesInit swaps these methods when the first AppScene is created.
    // Installing on LC's original-method alias afterwards keeps our geometry
    // last in the chain, irrespective of when fullscreen mode was enabled.
    NSString *name=class_getInstanceMethod(cls,NSSelectorFromString(@"hook__performUpdateWithoutActivation:"))?
        @"hook__performUpdateWithoutActivation:":@"_performUpdateWithoutActivation:";
    if(OrbitMethodMatches(cls,name,@encode(void),@[@"@?"]) || OrbitMethodMatches(cls,name,@encode(void),@[@"@"]))
        Replace(cls,name,(IMP)FinalSceneSettings,&OriginalFinalSettings);
}
static void FindWindows(UIViewController *controller,NSMutableSet *found) {
    if(!controller || [found containsObject:controller]) return;
    if([controller isKindOfClass:WindowClass]) {
        [found addObject:controller];
        id scene=SceneController(controller);
        NSString *bundle=[scene bundleId],*container=[scene dataUUID];
        if(bundle.length && container.length)
            [LCOrbitMultitask recordWindow:controller bundle:bundle container:container];
    }
    for(UIViewController *child in controller.childViewControllers) FindWindows(child,found);
    FindWindows(controller.presentedViewController,found);
}

static void PiPStopped(id manager,SEL selector,id controller) {
    ((void(*)(id,SEL,id))OriginalPiPStopped)(manager,selector,controller);
    // LC first puts content back and clears shouldIgnoreSceneUpdates. This
    // also finishes a snapshot restoration deferred for LC's manual PiP.
    dispatch_async(dispatch_get_main_queue(),^{[LCOrbitMultitask refreshPresentation];});
}

static void PiPStarting(id manager,SEL selector,id controller) {
    [LCOrbitTaskSwitcher dismiss];
    ((void(*)(id,SEL,id))OriginalPiPStarting)(manager,selector,controller);
}

@implementation LCOrbitMultitask (Presentation)
+ (BOOL)requiresUpdatedNativeHost {
    if(@available(iOS 16.1,*)) {} else return NO;
    if(!UIApplication.sharedApplication.supportsMultipleScenes) return NO;
    Class manager=HostClass(@"MultitaskWindowManager");
    return ![manager respondsToSelector:NSSelectorFromString(@"orbitSupportsNativeTaskWindows")];
}
// Historical UI API reports the switch, not whether the Guest owns the inset.
+ (NSInteger)topInsetModeForBundle:(NSString *)bundle {
    if(PhysicalTopAvoidanceEnabled(bundle)) return 2;
    return UIKitTopInsetEnhanced(bundle)?1:0;
}
+ (void)setTopInsetMode:(NSInteger)mode forBundle:(NSString *)bundle {
    if(!bundle.length || mode<0 || mode>2) return;
    // Mutually exclusive modes: default, full-window UIKit recovery, legacy
    // physical avoidance. Never change settings for unrelated installations.
    [LCOrbitStorage setObject:@(mode==2)
                      forKey:[@"guestOwnTopInset." stringByAppendingString:bundle]
                      module:@"LCFloatingMenu"];
    [LCOrbitStorage setObject:@(mode==1)
                      forKey:[@"uikitTopInset." stringByAppendingString:bundle]
                      module:@"LCFloatingMenu"];
    for(UIViewController *window in [self windows])
        if([[(id)SceneController(window) bundleId] isEqual:bundle]) {
            objc_setAssociatedObject(window,&UIKitSyncSignatureKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    [LCOrbitGuestUIKitDiagnostics synchronizeUIKitModesToGuests];
    [self refreshPresentation];
}
+ (BOOL)usesAppTopInsetForBundle:(NSString *)bundle { return PhysicalTopAvoidanceEnabled(bundle); }
+ (void)setUsesAppTopInset:(BOOL)enabled forBundle:(NSString *)bundle {
    if(!bundle.length) return;
    [LCOrbitStorage setObject:@(enabled) forKey:[@"guestOwnTopInset." stringByAppendingString:bundle] module:@"LCFloatingMenu"];
    for(UIViewController *window in [self windows])
        if([[(id)SceneController(window) bundleId] isEqual:bundle]) {
            objc_setAssociatedObject(window,&UIKitSyncSignatureKey,nil,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
    [LCOrbitGuestUIKitDiagnostics synchronizeUIKitModesToGuests];
    [self refreshPresentation];
}
+ (BOOL)installHooksWithError:(NSError **)error {
    static BOOL installed=NO;
    if(installed) return YES;
    WindowClass=HostClass(@"DecoratedAppSceneViewController");
    DockClass=HostClass(@"MultitaskDockManager");
    Class sceneClass=HostClass(@"AppSceneViewController");
    NSArray *methods=@[
        @[@"initWindowName:bundleId:dataUUID:rootVC:",@"@",@[@"@",@"@",@"@",@"@"]],
        @[@"setupDecoratedView",@"v",@[]],@[@"updateVerticalConstraints",@"v",@[]],
        @[@"minimizeWindow",@"v",@[]],
        @[@"updateOriginalFrame",@"v",@[]],@[@"appSceneVCWillActivateScene:",@"v",@[@"@"]],
        @[@"updateMaximizedFrameWithSettings:",@"v",@[@"@"]],
        @[@"updateMaximizedSafeAreaWithSettings:",@(@encode(UIEdgeInsets)),@[@"@"]],
        @[@"appSceneVC:didUpdateFromSettings:transitionContext:lifecycleActionType:",@"v",@[@"@",@"@",@"@",@(@encode(uint32_t))]],
        @[@"appSceneVCAppDidExit:",@"v",@[@"@"]],
        @[@"appSceneVC:didInitializeWithError:",@"v",@[@"@",@"@"]],
        @[@"viewDidLayoutSubviews",@"v",@[]],
        @[@"appSceneVC",@"@",@[]],@[@"navigationBar",@"@",@[]],
        @[@"resizeHandle",@"@",@[]],@[@"activatedVerticalConstraints",@"@",@[]],
        @[@"setActivatedVerticalConstraints:",@"v",@[@"@"]],
        @[@"isMaximized",@(@encode(BOOL)),@[]],
        @[@"setIsMaximized:",@"v",@[@(@encode(BOOL))]],
        @[@"scaleRatio",@(@encode(CGFloat)),@[]],
        @[@"setScaleRatio:",@"v",@[@(@encode(CGFloat))]],
        @[@"pidAvailableHandler",@"@?",@[]]];
    Class hostingClass=HostClass(@"VirtualWindowsHostView");
    BOOL compatible=[WindowClass isSubclassOfClass:UIViewController.class] && sceneClass && DockClass &&
        [hostingClass isSubclassOfClass:UIView.class] && OrbitMethodMatches(hostingClass,@"bringSubviewToFront:",@encode(void),@[@"@"]);
    for(NSArray *method in methods)
        compatible=compatible && OrbitMethodMatches(WindowClass,method[0],[method[1] UTF8String],method[2]);
    for(NSString *method in @[@"showDock",@"showDockFromHidden",@"toggleDockVisibility",@"hideDock"])
        compatible=compatible && OrbitMethodMatches(DockClass,method,@encode(void),@[]);
    compatible=compatible && OrbitMethodMatches(sceneClass,@"updateSettingsWithBlock:",@encode(void),@[@"@?"])
        && OrbitMethodMatches(sceneClass,@"setUpAppPresenter",@encode(void),@[])
        && OrbitMethodMatches(sceneClass,@"delegate",@encode(id),@[])
        && OrbitMethodMatches(sceneClass,@"setScaleRatio:",@encode(void),@[@(@encode(CGFloat))])
        && OrbitMethodMatches(sceneClass,@"contentView",@encode(id),@[])
        && OrbitMethodMatches(sceneClass,@"presenter",@encode(id),@[])
        && OrbitMethodMatches(sceneClass,@"isAppRunning",@encode(BOOL),@[]);
    Class remoteClass=HostClass(@"FBScene");
    // A real UIWindow callback catches Swift's deferred addSubview even if
    // its internal showDock() call bypasses the Objective-C selector hook.
    compatible=compatible && OrbitMethodMatches(UIWindow.class,@"didAddSubview:",@encode(void),@[@"@"]);
    compatible=compatible && (OrbitMethodMatches(remoteClass,@"_performUpdateWithoutActivation:",@encode(void),@[@"@?"]) ||
        OrbitMethodMatches(remoteClass,@"_performUpdateWithoutActivation:",@encode(void),@[@"@"]));
    Class parametersClass=HostClass(@"FBSMutableSceneParameters");
    compatible=compatible && (OrbitMethodMatches(parametersClass,@"updateSettingsWithBlock:",@encode(void),@[@"@?"]) ||
        OrbitMethodMatches(parametersClass,@"updateSettingsWithBlock:",@encode(void),@[@"@"]));
    if(!compatible || class_getInstanceMethod(WindowClass,NSSelectorFromString(@"orbit_activate")) ||
       class_getInstanceMethod(WindowClass,NSSelectorFromString(@"orbit_setVisible:"))) {
        if(error) *error=[NSError errorWithDomain:@"LCOrbitMultitask" code:1 userInfo:
            @{NSLocalizedDescriptionKey:@"当前 LC 的多任务窗口接口不兼容，未启用全屏接管。"}];
        return NO;
    }
    class_addMethod(WindowClass,NSSelectorFromString(@"orbit_setVisible:"),(IMP)SetVisible,"v@:B");
    class_addMethod(WindowClass,NSSelectorFromString(@"orbit_activate"),(IMP)Activate,"v@:");
    Replace(WindowClass,@"initWindowName:bundleId:dataUUID:rootVC:",(IMP)InitWindow,&OriginalInit);
    Replace(WindowClass,@"setupDecoratedView",(IMP)Setup,&OriginalSetup);
    Replace(WindowClass,@"updateVerticalConstraints",(IMP)Vertical,&OriginalVertical);
    Replace(WindowClass,@"updateMaximizedFrameWithSettings:",(IMP)Frame,&OriginalFrame);
    Replace(WindowClass,@"updateMaximizedSafeAreaWithSettings:",(IMP)SafeArea,&OriginalSafeArea);
    Replace(WindowClass,@"appSceneVC:didUpdateFromSettings:transitionContext:lifecycleActionType:",(IMP)Settings,&OriginalSettings);
    Replace(WindowClass,@"appSceneVCAppDidExit:",(IMP)Exited,&OriginalExit);
    Replace(WindowClass,@"appSceneVC:didInitializeWithError:",(IMP)Initialized,&OriginalInitialized);
    Replace(WindowClass,@"viewDidLayoutSubviews",(IMP)Layout,&OriginalLayout);
    Replace(WindowClass,@"minimizeWindow",(IMP)Minimize,&OriginalMinimize);
    Replace(DockClass,@"showDock",(IMP)ShowDock,&OriginalShowDock);
    Replace(DockClass,@"showDockFromHidden",(IMP)ShowHidden,&OriginalShowHidden);
    Replace(DockClass,@"toggleDockVisibility",(IMP)ToggleDock,&OriginalToggleDock);
    Replace(UIWindow.class,@"didAddSubview:",(IMP)WindowDidAddSubview,&OriginalWindowDidAddSubview);
    Replace(hostingClass,@"bringSubviewToFront:",(IMP)HostingBringToFront,&OriginalBringToFront);
    Replace(sceneClass,@"updateSettingsWithBlock:",(IMP)SceneSettings,&OriginalSceneSettings);
    Replace(parametersClass,@"updateSettingsWithBlock:",(IMP)InitialSceneSettings,&OriginalInitialSettings);
    Replace(sceneClass,@"setUpAppPresenter",(IMP)PresenterReady,&OriginalPresenter);
    Class pipClass=HostClass(@"PiPManager");
    if(OrbitMethodMatches(pipClass,@"pictureInPictureControllerWillStartPictureInPicture:",@encode(void),@[@"@"]))
        Replace(pipClass,@"pictureInPictureControllerWillStartPictureInPicture:",(IMP)PiPStarting,&OriginalPiPStarting);
    if(OrbitMethodMatches(pipClass,@"pictureInPictureControllerDidStopPictureInPicture:",@encode(void),@[@"@"]))
        Replace(pipClass,@"pictureInPictureControllerDidStopPictureInPicture:",(IMP)PiPStopped,&OriginalPiPStopped);
    installed=YES;
    return YES;
}
+ (void)refreshPresentation {
    if(!NSThread.isMainThread) { dispatch_async(dispatch_get_main_queue(),^{[self refreshPresentation];});return; }
    if(!WindowClass || ![LCOrbitHost isHostUI]) return;
    NSMutableSet *found=[NSMutableSet set];
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(![scene isKindOfClass:UIWindowScene.class]) continue;
        for(UIWindow *window in ((UIWindowScene *)scene).windows)
            FindWindows(window.rootViewController,found);
    }
    // Persist visibility across deferred native Dock animations and mode changes.
    SyncNativeDockSurface();
    ScheduleNativeDockSync();
    if(Fullscreen() && found.count) {
        InstallFinalSceneHook();
        UIViewController *active=[self activeWindow];
        // activeWindow is cleared by showHome/didHideWindow, so a tracked
        // active guest should be foreground. Rotation (landscape ->
        // portrait) can leave its view hidden/alpha 0 with stale
        // landscape geometry; treating that as "no active" left the
        // opened app gone and its card grey. Re-activate it instead,
        // but only if it is still in the host hierarchy.
        if(active && ![found containsObject:active]) active=nil;
        // Cold entry into LC: no tracked active guest means the user is
        // on the host home. Picking an arbitrary visible restored guest
        // here foregrounded it over the host UI (parts missing, taps
        // going to the guest) until the user re-entered.
        for(UIViewController *window in found) LayoutFullscreen(window);
        if(active && !OrbitPiPProtectedWindow(active)) {
            // Tracked ActiveWindow can be stale (native reorder /
            // grid launch bypassed orbit_activate): re-activating a
            // hidden stale guest hid the app actually on screen,
            // which then vanished on deck exit / foreground return.
            BOOL activeVisible=!active.view.hidden&&active.view.alpha>.01&&active.view.window;
            BOOL otherVisible=NO;
            if(!activeVisible) for(UIViewController *window in found) {
                if(window!=active&&!window.view.hidden&&window.view.alpha>.01&&window.view.window) {
                    otherVisible=YES;break;
                }
            }
            if(activeVisible||!otherVisible)
                Activate(active,NSSelectorFromString(@"orbit_activate"));
        }
    } else {
        BOOL restored=NO;
        for(UIViewController *window in found) {
            restored|=objc_getAssociatedObject(window,&SnapshotKey)!=nil;
            RestoreAppearance(window);
        }
        if(restored && OriginalShowDock) {
            ((void(*)(id,SEL))OriginalShowDock)(Dock(),NSSelectorFromString(@"showDock"));
            // LC's hide animation clears isVisible only in its completion.
            // A quick off/on/off must not leave the restored Dock invisible.
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(.5*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
                if(!Fullscreen() && [LCOrbitMultitask windows].count)
                    ((void(*)(id,SEL))OriginalShowDock)(Dock(),NSSelectorFromString(@"showDock"));
            });
        }
    }
}
@end
