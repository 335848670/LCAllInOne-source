#import "LCOrbitOverlayManager.h"
#import <math.h>

// Transparent regions must not steal interaction from the active Guest.
@interface LCOrbitPassThroughView : UIView @end
@implementation LCOrbitPassThroughView
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    // Do not gate on our own bounds: after a rotation the parent
    // chain can keep stale (swapped) bounds while the orb is drawn
    // at the correct new position outside those bounds. The stock
    // hitTest then returns nil without ever checking subviews, so
    // the faded ball was visible but every wake tap fell through,
    // in landscape and after returning to portrait alike. Walk
    // subviews directly, like the secure field below.
    if(self.hidden || self.alpha<=0.01 || !self.userInteractionEnabled) return nil;
    for(UIView *sub in self.subviews.reverseObjectEnumerator) {
        if(sub.hidden || sub.alpha<=0.01 || !sub.userInteractionEnabled) continue;
        CGPoint p=[self convertPoint:point toView:sub];
        UIView *hit=[sub hitTest:p withEvent:event];
        if(hit && hit!=self) return hit;
    }
    return nil;
}
@end
// 基于 iOS 原生 secureTextEntry 图层实现防截屏/录屏隐身，同时保持空白区域 100% 触摸穿透、绝不抢占焦点
@interface LCOrbitSecurePassThroughField : UITextField @end
@implementation LCOrbitSecurePassThroughField
- (BOOL)canBecomeFirstResponder { return NO; }
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    for (UIView *sub in self.subviews.reverseObjectEnumerator) {
        if (sub.hidden || sub.alpha <= 0.01) continue;
        CGPoint p = [self convertPoint:point toView:sub];
        UIView *hit = [sub hitTest:p withEvent:event];
        if (hit && hit != sub && hit != self) return hit;
    }
    return nil;
}
@end
@interface LCOrbitPassThroughWindow : UIWindow @end
@implementation LCOrbitPassThroughWindow
- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event {
    // No notification broadcast here: hitTest runs on every touch
    // routing pass, and nothing in the integrated plugin listens
    // for a screen-touched note -- it was pure overhead plus a
    // synchronous re-entrancy hazard mid-hitTest.
    // Same stale-bounds bypass as the pass-through view: the window
    // and root view can lag a rotation (landscape size on a portrait
    // screen or the reverse), and the stock hitTest would reject
    // points outside those bounds before reaching the orb. Walk the
    // root view's subviews (the module layers) directly.
    UIView *root=self.rootViewController.view;
    if(root) {
        // Presented content (alerts, sheets) lives in a presentation
        // container that is a direct window subview, not inside the
        // root view's module layers. Walking only root.subviews made
        // such alerts render with dead buttons: every touch fell
        // through to the host below and the alert could not be
        // dismissed. Walk the window's own subviews first (topmost
        // first, so a presented alert wins over the orb where they
        // overlap); the transition/root/module views resolve to
        // root or a pass-through layer on empty areas and are
        // filtered out, so empty space still passes through.
        for(UIView *sub in self.subviews.reverseObjectEnumerator) {
            if(sub==root || sub.hidden || sub.alpha<=0.01 ||
               !sub.userInteractionEnabled) continue;
            CGPoint p=[self convertPoint:point toView:sub];
            UIView *hit=[sub hitTest:p withEvent:event];
            if(hit && hit!=self && hit!=root &&
               ![hit isKindOfClass:LCOrbitPassThroughView.class]) return hit;
        }
        for(UIView *sub in root.subviews.reverseObjectEnumerator) {
            if(sub.hidden || sub.alpha<=0.01 || !sub.userInteractionEnabled) continue;
            CGPoint p=[self convertPoint:point toView:sub];
            UIView *hit=[sub hitTest:p withEvent:event];
            if(hit && hit!=self && hit!=root &&
               ![hit isKindOfClass:LCOrbitPassThroughView.class]) return hit;
        }
        return nil;
    }
    UIView *target=[super hitTest:point withEvent:event];
    if(target==self || [target isKindOfClass:LCOrbitPassThroughView.class])return nil;
    return target;
}
@end

@interface LCOrbitOverlayViewController : UIViewController
@property(nonatomic,weak) LCOrbitOverlayManager *manager;
@end
@implementation LCOrbitOverlayViewController
- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskPortrait|UIInterfaceOrientationMaskLandscapeLeft|UIInterfaceOrientationMaskLandscapeRight; }
- (void)viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator {
    [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
    __weak typeof(self) weakSelf=self;
    [coordinator animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext> _Nonnull context) {
        [weakSelf.manager updateFrame];
        [NSNotificationCenter.defaultCenter postNotificationName:@"LCOrbitOverlayLayoutDidChangeNotification" object:nil];
    } completion:^(id<UIViewControllerTransitionCoordinatorContext> _Nonnull context) {
        [weakSelf.manager updateFrame];
        [NSNotificationCenter.defaultCenter postNotificationName:@"LCOrbitOverlayLayoutDidChangeNotification" object:nil];
    }];
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    [self.manager updateFrame];
}
@end

@implementation LCOrbitOverlayManager {
    UIWindow *_window;
    NSMutableDictionary<NSString *,UIView *> *_modules;
    NSMutableDictionary<NSString *,LCOrbitSecurePassThroughField *> *_secureFields;
}
- (instancetype)init {
    if((self=[super init])) {
        _modules=[NSMutableDictionary dictionary];
        _secureFields=[NSMutableDictionary dictionary];
    }
    return self;
}
- (UIWindow *)window { return _window; }
- (void)clearScene {
    if(_window.rootViewController&&[_window.rootViewController respondsToSelector:@selector(setManager:)])
        [(id)_window.rootViewController setManager:nil];
    for(UIView *layer in _modules.allValues) [layer removeFromSuperview];
    [_modules removeAllObjects];
    for(UIView *field in _secureFields.allValues) [field removeFromSuperview];
    [_secureFields removeAllObjects];
    _window.hidden=YES;
    _window.rootViewController=nil;
    _window=nil;
}
- (UIView *)mountModule:(NSString *)identifier inScene:(UIWindowScene *)scene {
    NSAssert(NSThread.isMainThread,@"Overlay UI must be used on the main thread");
    if(!identifier.length || !scene) return nil;
    if(_window && _window.windowScene!=scene) [self clearScene];
    if(!_window) {
        CGRect frame=scene.coordinateSpace.bounds;
        if(!isfinite(frame.origin.x) || !isfinite(frame.origin.y) ||
           !isfinite(frame.size.width) || !isfinite(frame.size.height) ||
           frame.size.width<=0 || frame.size.height<=0) return nil;
        LCOrbitPassThroughWindow *window=[[LCOrbitPassThroughWindow alloc] initWithWindowScene:scene];
        window.frame=frame;
        window.backgroundColor=UIColor.clearColor;
        // Above the multitask card overview (Normal+80): at +75 the
        // ball showed through the transparent card page but every
        // tap landed on the overview window, so single-tap home /
        // double-tap / long-press settings were dead there. The
        // pass-through hit test still lets all other touches fall
        // through to the cards underneath.
        window.windowLevel=UIWindowLevelNormal+85;
        LCOrbitOverlayViewController *vc=[LCOrbitOverlayViewController new];
        vc.manager=self;
        vc.view.backgroundColor=UIColor.clearColor;
        window.rootViewController=vc;
        // Publish the reference before the visibility notification can fire.
        _window=window;
    }
    [self updateFrame];
    UIView *layer=_modules[identifier];
    if(!layer) {
        layer=[[LCOrbitPassThroughView alloc] initWithFrame:_window.rootViewController.view.bounds];
        layer.backgroundColor=UIColor.clearColor;
        layer.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        [_window.rootViewController.view addSubview:layer];
        _modules[identifier]=layer;
    }
    // Mount the module before displaying. Never make the overlay the key window.
    // Always re-assert visibility: an existing window/layer hidden by
    // a lifecycle pass otherwise left the orb permanently invisible.
    layer.hidden=NO;
    if(layer.alpha<1)layer.alpha=1;
    _window.hidden=NO;
    return layer;
}
- (void)updateFrame {
    if(!_window) return;
    // Authoritative size from the scene orientation + screen long/
    // short sides. coordinateSpace/root-view bounds can keep the
    // pre-rotation swapped size after a landscape video returns to
    // portrait (and vice versa); trusting them left the module
    // layer half-screen sized with the orb drawn outside it.
    CGSize screenSize=UIScreen.mainScreen.bounds.size;
    CGFloat shortSide=MIN(screenSize.width,screenSize.height);
    CGFloat longSide=MAX(screenSize.width,screenSize.height);
    UIInterfaceOrientation orient=_window.windowScene.interfaceOrientation;
    CGSize size;
    if(orient==UIInterfaceOrientationLandscapeLeft ||
       orient==UIInterfaceOrientationLandscapeRight)
        size=CGSizeMake(longSide,shortSide);
    else if(orient==UIInterfaceOrientationPortrait ||
            orient==UIInterfaceOrientationPortraitUpsideDown)
        size=CGSizeMake(shortSide,longSide);
    else
        size=_window.windowScene.coordinateSpace.bounds.size;
    if(!isfinite(size.width) || !isfinite(size.height) ||
       size.width<=0 || size.height<=0) return;
    CGRect frame=CGRectMake(0,0,size.width,size.height);
    if(!CGRectEqualToRect(_window.frame,frame)) _window.frame=frame;
    if(!CGRectEqualToRect(_window.bounds,frame)) _window.bounds=frame;
    UIView *root=_window.rootViewController.view;
    if(root && CGAffineTransformIsIdentity(root.transform) &&
       !CGRectEqualToRect(root.frame,frame)) {
        root.frame=frame;
        root.bounds=frame;
    }
    for(LCOrbitSecurePassThroughField *field in _secureFields.allValues) {
        if(!CGRectEqualToRect(field.frame,frame)) field.frame=frame;
        UIView *host=field.subviews.firstObject;
        if(host && !CGRectEqualToRect(host.frame,field.bounds)) host.frame=field.bounds;
    }
    for(UIView *layer in _modules.allValues) {
        // Layer follows the authoritative window size, not a
        // possibly stale superview bounds.
        if(!CGRectEqualToRect(layer.frame,frame)) layer.frame=frame;
    }
}
- (void)unmountModule:(NSString *)identifier {
    if(!identifier.length)return;
    UIView *layer=_modules[identifier];
    [layer removeFromSuperview];
    [_modules removeObjectForKey:identifier];
    LCOrbitSecurePassThroughField *field=_secureFields[identifier];
    [field removeFromSuperview];
    [_secureFields removeObjectForKey:identifier];
    if(_modules.count==0) [self clearScene];
}
- (void)setModule:(NSString *)identifier visible:(BOOL)visible {
    if(!identifier.length)return;
    _modules[identifier].hidden=!visible;
}
- (void)setModule:(NSString *)identifier hideInScreenshot:(BOOL)hidden {
    if(!_window || !identifier.length) return;
    UIView *layer=_modules[identifier];
    UIView *root=_window.rootViewController.view;
    if(!layer || !root) return;
    LCOrbitSecurePassThroughField *existing=_secureFields[identifier];
    if(hidden) {
        if(existing && layer.superview==existing.subviews.firstObject) return;
        LCOrbitSecurePassThroughField *field=existing;
        if(!field) {
            field=[[LCOrbitSecurePassThroughField alloc] initWithFrame:root.bounds];
            field.secureTextEntry=YES;
            field.enabled=NO;
            field.userInteractionEnabled=YES;
            field.backgroundColor=UIColor.clearColor;
            field.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
            [root addSubview:field];
            [field layoutIfNeeded];
            _secureFields[identifier]=field;
        }
        UIView *secureHost=field.subviews.firstObject;
        if(secureHost) {
            secureHost.userInteractionEnabled=YES;
            secureHost.frame=field.bounds;
            secureHost.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
            [layer removeFromSuperview];
            layer.frame=secureHost.bounds;
            [secureHost addSubview:layer];
        } else {
            // 降级兜底：若系统未暴露安全子容器则保持原普通承载，绝不丢视图
            [field removeFromSuperview];
            [_secureFields removeObjectForKey:identifier];
        }
    } else if(existing) {
        [layer removeFromSuperview];
        layer.frame=root.bounds;
        [root addSubview:layer];
        [existing removeFromSuperview];
        [_secureFields removeObjectForKey:identifier];
    }
}
@end
