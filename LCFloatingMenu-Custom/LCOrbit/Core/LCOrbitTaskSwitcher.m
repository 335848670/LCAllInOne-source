#import "LCOrbitTaskSwitcher.h"
#import "LCOrbitMultitask.h"
#import "LCOrbitStorage.h"
#import "LCOrbitKeepAlive.h"
#import <objc/message.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIGestureRecognizerSubclass.h>
#import <math.h>

// Scrolling must start from a card/icon, not only from blank
// gaps (same rule as the App/source pages): content touches are
// delivered at once (delaysContentTouches=NO), and UIScrollView's
// default touchesShouldCancelInContentView: returns NO for
// UIControl content (dock icons), which prevents the scroll
// from starting at all. Always allow cancelling once the finger
// moves far enough to scroll; still taps are untouched.
@interface LCOrbitScrollView : UIScrollView
@end
@implementation LCOrbitScrollView
- (BOOL)touchesShouldCancelInContentView:(UIView *)view {
    (void)view;
    return YES;
}
@end

static id TaskObject(id object,SEL selector) {
    return [object respondsToSelector:selector]?((id(*)(id,SEL))objc_msgSend)(object,selector):nil;
}
// updateDeck/updateLiveGeometry run on every scroll frame (and
// inside entrance/dismiss animators). Writing an unchanged
// frame/transform/alpha still invalidates layout/render state,
// so only write values that actually moved. Inside an animator
// the model value differs from the target, so animations still
// interpolate exactly as before.
static inline void TaskSetFrame(UIView *view,CGRect frame) {
    if(view&&!CGRectEqualToRect(view.frame,frame))view.frame=frame;
}
static inline void TaskSetAlpha(UIView *view,CGFloat alpha) {
    if(view&&fabs(view.alpha-alpha)>.001)view.alpha=alpha;
}
static inline void TaskSetHidden(UIView *view,BOOL hidden) {
    if(view&&view.hidden!=hidden)view.hidden=hidden;
}
// 0 means closest to the home-indicator safe area; larger values lift the Dock.
// Read once when the overview opens instead of loading preferences during layout.
// A low-power switcher option. One real scene stays live; other cards render
// static app icons without ever un-hiding or resizing their remote windows.
static BOOL TaskActivePreviewOnly(void) {
    // Slim dot build: cards must show the real app content, not static
    // icon posters. Ignore the old low-power preference (which could be
    // left on from the full FloatingMenu settings) so every running
    // task gets a live placement in the deck.
    return NO;
}
static CGFloat TaskDockBottomGap(void) {
    id stored=[[LCOrbitStorage preferences] objectForKey:@"LCFloatingMenu.adaptiveDockBottomGap"];
    CGFloat gap=stored?[stored doubleValue]:4;
    return isfinite(gap)?fmax(0,fmin(80,gap)):4;
}
// The drawer's 弹出动画 setting, read the same way the drawer itself reads it:
// 0 = one after another, 1 = all at once, 2 = no animation at all.
static NSInteger TaskPopMode(void) {
    id stored=[[LCOrbitStorage preferences] objectForKey:@"LCFloatingMenu.popAnimation"];
    CGFloat value=stored?[stored doubleValue]:0;
    if(!isfinite(value))return 0;
    return value<.5?0:(value<1.5?1:2);
}
static BOOL TaskUsesPiP(UIViewController *window) {
    id scene=TaskObject(window,NSSelectorFromString(@"appSceneVC"));
    SEL ignoreSelector=NSSelectorFromString(@"shouldIgnoreSceneUpdates");
    return [scene respondsToSelector:ignoreSelector] && ((BOOL(*)(id,SEL))objc_msgSend)(scene,ignoreSelector);
}
static UIView *TaskFirstResponder(UIView *view) {
    if(view.isFirstResponder) return view;
    for(UIView *child in view.subviews) { UIView *responder=TaskFirstResponder(child);if(responder)return responder; }
    return nil;
}
static BOOL SameGuest(NSDictionary *app,NSDictionary *task) {
    return [app[@"path"] isEqual:task[@"path"]]&&[app[@"uuid"] isEqual:task[@"uuid"]]&&[app[@"folder"] isEqual:task[@"folder"]];
}
// The tracked ActiveWindow can be stale: LC can foreground a guest by
// reordering its hosting view (or via the grid's launch URL) without going
// through orbit_activate, leaving ActiveWindow pointing at the previous
// app. The deck then centered that previous app while the app the user is
// actually using peeked in from the side. Trust what is on screen first:
// a task whose view is effectively visible and covers a substantial part
// of the scene, choosing the topmost such view when several are stacked.
static CGFloat TaskViewVisibleFraction(UIView *view,UIWindowScene *scene) {
    if(!view||!view.window||view.window.windowScene!=scene)return 0;
    for(UIView *ancestor=view;ancestor;ancestor=ancestor.superview) {
        if(ancestor.hidden||ancestor.alpha<.01)return 0;
        if(ancestor==view.window)break;
    }
    CGRect frame=[view convertRect:view.bounds toView:nil];
    CGRect visible=CGRectIntersection(frame,scene.coordinateSpace.bounds);
    if(CGRectIsEmpty(visible)||CGRectIsEmpty(frame))return 0;
    CGFloat sceneArea=scene.coordinateSpace.bounds.size.width*scene.coordinateSpace.bounds.size.height;
    return sceneArea>0?(visible.size.width*visible.size.height)/sceneArea:0;
}
static NSArray<NSArray<NSNumber *> *> *TaskViewStackingPath(UIView *view) {
    NSMutableArray<NSArray<NSNumber *> *> *path=[NSMutableArray array];
    for(UIView *branch=view;branch&&branch.superview;branch=branch.superview) {
        NSUInteger index=[branch.superview.subviews indexOfObject:branch];
        [path insertObject:@[@(branch.layer.zPosition),@(index==NSNotFound?0:index)] atIndex:0];
    }
    return path;
}
static NSComparisonResult TaskViewStackingCompare(UIView *a,UIView *b) {
    // Window level and scene window order decide first; the old compare
    // ignored both and treated equal prefixes as equal, so the last
    // enumerated visible task won arbitrarily.
    UIWindow *windowA=a.window,*windowB=b.window;
    if(windowA!=windowB) {
        if(fabs(windowA.windowLevel-windowB.windowLevel)>.001)
            return windowA.windowLevel>windowB.windowLevel?NSOrderedDescending:NSOrderedAscending;
        NSArray<UIWindow *> *windows=windowA.windowScene.windows;
        NSUInteger indexA=[windows indexOfObject:windowA],indexB=[windows indexOfObject:windowB];
        if(indexA!=NSNotFound&&indexB!=NSNotFound&&indexA!=indexB)
            return indexA>indexB?NSOrderedDescending:NSOrderedAscending;
    }
    NSArray<NSArray<NSNumber *> *> *pathA=TaskViewStackingPath(a);
    NSArray<NSArray<NSNumber *> *> *pathB=TaskViewStackingPath(b);
    NSUInteger count=MIN(pathA.count,pathB.count);
    for(NSUInteger index=0;index<count;index++) {
        CGFloat zA=pathA[index][0].doubleValue,zB=pathB[index][0].doubleValue;
        if(fabs(zA-zB)>.001)return zA>zB?NSOrderedDescending:NSOrderedAscending;
        NSUInteger orderA=pathA[index][1].unsignedIntegerValue;
        NSUInteger orderB=pathB[index][1].unsignedIntegerValue;
        if(orderA!=orderB)return orderA>orderB?NSOrderedDescending:NSOrderedAscending;
    }
    if(pathA.count!=pathB.count)
        return pathA.count>pathB.count?NSOrderedDescending:NSOrderedAscending;
    return NSOrderedSame;
}

static void SuppressLayerInput(CALayer *layer,NSMapTable<CALayer *,NSNumber *> *saved) {
    SEL get=NSSelectorFromString(@"allowsHitTesting"),set=NSSelectorFromString(@"setAllowsHitTesting:");
    if([layer respondsToSelector:get]&&[layer respondsToSelector:set]) {
        if(![saved objectForKey:layer])
            [saved setObject:@(((BOOL(*)(id,SEL))objc_msgSend)(layer,get)) forKey:layer];
        ((void(*)(id,SEL,BOOL))objc_msgSend)(layer,set,NO);
    }
}

static void SuppressRemoteLayers(CALayer *layer,Class hostClass,NSMapTable<CALayer *,NSNumber *> *saved) {
    if([layer isKindOfClass:hostClass])SuppressLayerInput(layer,saved);
    for(CALayer *child in layer.sublayers)SuppressRemoteLayers(child,hostClass,saved);
}

@interface LCOrbitTaskPlacement : NSObject
@property(nonatomic,strong) UIViewController *controller;
@property(nonatomic,strong) UIView *view;
@property(nonatomic,strong) UIView *parent;
@property(nonatomic,strong) UIView *shadow;
@property(nonatomic,strong) NSArray<NSLayoutConstraint *> *externalConstraints;
@property(nonatomic) CGRect originalFrame;
@property(nonatomic) CGPoint center;
@property(nonatomic) CGAffineTransform transform;
@property(nonatomic) BOOL clipsToBounds;
@property(nonatomic) CGFloat alpha, cornerRadius, depth;
@property(nonatomic) CGFloat shadowRadius;
// Cached overview->parent coordinate mapping (uniform scale + offset),
// refreshed on settled updates. Scroll frames use it to place the live
// surface with plain arithmetic instead of convertRect: through two
// window hierarchies for every card on every frame.
@property(nonatomic) CGFloat parentScale;
@property(nonatomic) CGPoint parentOffset;
@property(nonatomic) BOOL parentMappingValid;
@property(nonatomic,copy) CALayerCornerCurve cornerCurve;
@property(nonatomic,strong) UIView *firstResponder;
@property(nonatomic,strong) NSMapTable<CALayer *,NSNumber *> *layerInput;
@property(nonatomic,strong) NSMapTable<UIView *,NSMutableArray<NSNumber *> *> *revealedViews;
@property(nonatomic) BOOL hidden, interactive, accessibilityHidden, restored;
- (instancetype)initWithController:(UIViewController *)controller;
- (void)restore;
- (void)restoreConstraints;
- (void)suppressLayerInput;
@end
// Shared-ancestor reveal registry: several placements can share one
// hosting branch. The first to reveal it records the original state;
// it must only be re-hidden when the LAST placement using it restores.
// Per-placement maps re-hid the branch when one card was closed,
// greying every remaining card in the deck.
static NSMapTable<UIView *,NSMutableArray<NSNumber *> *> *RevealedViewRegistry(void) {
    static NSMapTable *registry;
    if(!registry) registry=[NSMapTable weakToStrongObjectsMapTable];
    return registry;
}
@implementation LCOrbitTaskPlacement
- (instancetype)initWithController:(UIViewController *)controller {
    if((self=[super init])) {
        _controller=controller;_view=controller.view;_parent=_view.superview;
        _hidden=_view.hidden;_interactive=_view.userInteractionEnabled;
        _accessibilityHidden=_view.accessibilityElementsHidden;
        // Only the foreground guest can own the active responder. Searching the
        // full UIKit tree of every background guest stalls large task decks.
        _firstResponder=controller==[LCOrbitMultitask activeWindow]?TaskFirstResponder(_view):nil;
        _originalFrame=[_view convertRect:_view.bounds toView:_parent];
        _center=_view.center;_transform=_view.transform;_alpha=_view.alpha;_depth=_view.layer.zPosition;
        _clipsToBounds=_view.clipsToBounds;_cornerRadius=_view.layer.cornerRadius;_cornerCurve=_view.layer.cornerCurve;
        NSMutableArray<NSLayoutConstraint *> *external=[NSMutableArray array];
        for(UIView *container=_parent;container;container=container.superview)for(NSLayoutConstraint *constraint in container.constraints)
            if(constraint.firstItem==_view||constraint.secondItem==_view)[external addObject:constraint];
        _externalConstraints=external;
        [NSLayoutConstraint deactivateConstraints:_externalConstraints];
        _layerInput=[NSMapTable weakToStrongObjectsMapTable];
        [self suppressLayerInput];
        // Grey-card guard: a background guest can be hidden at an
        // ancestor (hosting branch) or at its scene content view, not
        // just at the decorated view. Unhiding only the leaf then left
        // a transparent preview over the grey backdrop -- label, lock
        // and kill-all visible, no app content. Reveal the ancestor
        // chain and the scene content chain for the overview, and
        // restore their exact state on dismiss.
        _revealedViews=[NSMapTable weakToStrongObjectsMapTable];
        NSMutableArray<UIView *> *reveal=[NSMutableArray array];
        for(UIView *ancestor=_view;ancestor&&![ancestor isKindOfClass:UIWindow.class];ancestor=ancestor.superview)
            [reveal addObject:ancestor];
        id scene=TaskObject(controller,NSSelectorFromString(@"appSceneVC"));
        UIView *sceneView=[scene isKindOfClass:UIViewController.class]?[(UIViewController *)scene view]:nil;
        UIView *content=TaskObject(scene,NSSelectorFromString(@"contentView"));
        for(UIView *view in @[sceneView?:[NSNull null],content?:[NSNull null]])
            if([view isKindOfClass:UIView.class]&&![reveal containsObject:view]) [reveal addObject:view];
        for(UIView *view in reveal) {
            NSMutableArray<NSNumber *> *entry=[RevealedViewRegistry() objectForKey:view];
            if(!entry) {
                entry=[NSMutableArray arrayWithObjects:@(view.hidden),@(view.alpha),@0,nil];
                [RevealedViewRegistry() setObject:entry forKey:view];
            }
            entry[2]=@(entry[2].integerValue+1);
            [_revealedViews setObject:entry forKey:view];
            view.hidden=NO;
            if(view.alpha<1) view.alpha=1;
        }
        _view.hidden=NO;_view.alpha=1;_view.clipsToBounds=YES;
        _view.layer.cornerCurve=kCACornerCurveContinuous;

        _shadow=[UIView new];
        _shadow.userInteractionEnabled=NO;
        _shadow.layer.shadowColor=UIColor.blackColor.CGColor;
        // Soft native-style shadow. The old .30/10pt/8pt shadow on
        // EVERY card stacked up behind the compressed deck into a
        // dark ghost halo; updateLiveGeometry now shows it only on
        // the focal card (crossfading to the next), never stacked.
        _shadow.layer.shadowOpacity=.22;
        _shadow.layer.shadowRadius=14;
        _shadow.layer.shadowOffset=CGSizeMake(0,6);
        [_parent insertSubview:_shadow belowSubview:_view];
    }
    return self;
}
- (void)suppressLayerInput {
    // A hosted scene can receive touches at its Core Animation context
    // even when the enclosing UIKit view has userInteractionEnabled=NO.
    SuppressLayerInput(self.view.layer,self.layerInput);
    Class hostClass=NSClassFromString(@"CALayerHost");
    if(hostClass)SuppressRemoteLayers(self.view.layer,hostClass,self.layerInput);
}
- (void)restore {
    if(self.restored)return;
    self.restored=YES;
    [self.shadow removeFromSuperview];
    for(UIView *view in self.revealedViews) {
        NSMutableArray<NSNumber *> *entry=[self.revealedViews objectForKey:view];
        if(entry.count<3)continue;
        entry[2]=@(MAX(0,entry[2].integerValue-1));
        if(entry[2].integerValue==0) {
            // Only restore branches we actually revealed; a branch
            // that was visible at capture may have been legitimately
            // hidden by the host during the deck.
            if([entry[0] boolValue]||[entry[1] doubleValue]<1) {
                view.hidden=[entry[0] boolValue];view.alpha=[entry[1] doubleValue];
            }
            [RevealedViewRegistry() removeObjectForKey:view];
        }
    }
    [self.revealedViews removeAllObjects];
    self.view.hidden=self.hidden;self.view.userInteractionEnabled=self.interactive;
    self.view.accessibilityElementsHidden=self.accessibilityHidden;
    self.view.transform=self.transform;self.view.center=self.center;self.view.alpha=self.alpha;self.view.clipsToBounds=self.clipsToBounds;
    self.view.layer.cornerCurve=self.cornerCurve;self.view.layer.cornerRadius=self.cornerRadius;self.view.layer.zPosition=self.depth;
    SEL set=NSSelectorFromString(@"setAllowsHitTesting:");
    for(CALayer *layer in self.layerInput)
        ((void(*)(id,SEL,BOOL))objc_msgSend)(layer,set,[[self.layerInput objectForKey:layer] boolValue]);
    [self.layerInput removeAllObjects];
}
- (void)restoreConstraints {
    for(NSLayoutConstraint *constraint in self.externalConstraints) {
        id item=constraint.firstItem==self.view?constraint.secondItem:constraint.firstItem;
        UIView *other=[item isKindOfClass:UILayoutGuide.class]?[(UILayoutGuide *)item owningView]:item;
        if([other isKindOfClass:UIView.class]&&self.view.window&&self.view.window==other.window)constraint.active=YES;
    }
}
@end

@interface LCOrbitDockLaunchCover : UIViewController
@property(nonatomic,strong) NSDictionary *app;
@property(nonatomic,strong) NSUUID *token;
@property(nonatomic,strong) UIWindow *launchWindow;
@property(nonatomic,strong) CADisplayLink *displayLink;
@property(nonatomic) CFTimeInterval begunAt, mountedAt;
@property(nonatomic,weak) UIViewController *mountedGuest;
- (void)begin;
- (void)stop;
@end
static LCOrbitDockLaunchCover *ActiveLaunchCover;

@implementation LCOrbitDockLaunchCover
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor=[UIColor colorWithWhite:.13 alpha:1];
    NSNotificationCenter *center=NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(stopForNotification:) name:UIApplicationWillResignActiveNotification object:nil];
    [center addObserver:self selector:@selector(stopForNotification:) name:UISceneWillDeactivateNotification object:self.launchWindow.windowScene];
    [center addObserver:self selector:@selector(stopForNotification:) name:UISceneDidDisconnectNotification object:self.launchWindow.windowScene];
    [center addObserver:self selector:@selector(launchFailed:) name:LCOrbitMultitaskLaunchFailedNotification object:nil];
    [center addObserver:self selector:@selector(configurationChanged:) name:LCOrbitMultitaskConfigurationChangedNotification object:nil];
}
- (void)stopForNotification:(NSNotification *)notification { [self stop]; }
- (void)configurationChanged:(NSNotification *)notification {
    if(![LCOrbitMultitask usesAdaptiveSwitcher]||[LCOrbitMultitask usesNativeTaskWindows]||![LCOrbitMultitask isManagingWindows])[self stop];
}
- (void)launchFailed:(NSNotification *)notification {
    if(self.begunAt)[self stop];
}
- (void)begin {
    if(self.begunAt)return;
    self.begunAt=CACurrentMediaTime();
    self.displayLink=[CADisplayLink displayLinkWithTarget:self selector:@selector(checkPresentedGuest:)];
    // Reveal check on the display's own cadence: request the
    // same 80-120Hz range as every other plugin animation
    // instead of pinning the link to 60fps on ProMotion.
    if(@available(iOS 15.0,*))
        self.displayLink.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    else self.displayLink.preferredFramesPerSecond=60;
    [self.displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)checkPresentedGuest:(CADisplayLink *)link {
    if(link.timestamp-self.begunAt>30) {
        [self stop];
        return;
    }
    UIViewController *guest=[LCOrbitMultitask activeWindow];
    id guestScene=TaskObject(guest,NSSelectorFromString(@"appSceneVC"));
    UIView *content=TaskObject(guestScene,NSSelectorFromString(@"contentView"));
    BOOL ready=content.window.windowScene==self.launchWindow.windowScene
        && !CGRectIsEmpty(content.bounds) && !content.hidden && !guest.view.hidden && guest.view.alpha>.99;
    if(ready && guest!=self.mountedGuest) {
        ready=NO;
        for(NSDictionary *task in [LCOrbitMultitask runningTasksForApps:@[self.app]]) {
            if(task[@"window"]==guest&&SameGuest(self.app,task)){ready=YES;break;}
        }
    }
    if(!ready) {
        self.mountedGuest=nil;
        self.mountedAt=0;
        return;
    }
    if(self.mountedGuest!=guest) {
        self.mountedGuest=guest;
        self.mountedAt=link.timestamp;
        return;
    }
    // Let the mounted remote scene commit across display frames before
    // the cover reveals it. A process ID by itself is not a visual handoff.
    if(link.timestamp-self.mountedAt<.10)return;
    [self.displayLink invalidate];self.displayLink=nil;
    if(UIAccessibilityIsReduceMotionEnabled()) {[self stop];return;}
    // Same critically-damped 0.18s exit as the orb settings
    // panel, instead of a one-off ease curve.
    [UIView animateWithDuration:.18 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0 options:UIViewAnimationOptionBeginFromCurrentState animations:^{self.view.alpha=0;} completion:^(BOOL finished){[self stop];}];
}
- (void)stop {
    [self.displayLink invalidate];self.displayLink=nil;
    [NSNotificationCenter.defaultCenter removeObserver:self];
    UIWindow *window=self.launchWindow;
    self.launchWindow=nil;
    window.hidden=YES;window.rootViewController=nil;
    if(ActiveLaunchCover==self)ActiveLaunchCover=nil;
}
@end

static void KeepDockLaunchCover(UIWindowScene *scene,NSDictionary *app,UIView *surface,UIView *icon) {
    [ActiveLaunchCover stop];
    LCOrbitDockLaunchCover *cover=[LCOrbitDockLaunchCover new];
    cover.app=app;
    cover.token=NSUUID.UUID;
    cover.launchWindow=[[UIWindow alloc] initWithWindowScene:scene];
    cover.launchWindow.accessibilityIdentifier=@"orbit.dock.launch-cover";
    // Keep the existing floating menu's alert presenter above the cover.
    cover.launchWindow.windowLevel=UIWindowLevelNormal+74;
    cover.launchWindow.rootViewController=cover;
    cover.view.frame=cover.launchWindow.bounds;
    [cover.view addSubview:surface];
    surface.frame=cover.view.bounds;
    surface.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    surface.layer.cornerRadius=0;
    icon.center=CGPointMake(CGRectGetMidX(surface.bounds),CGRectGetMidY(surface.bounds));
    icon.autoresizingMask=UIViewAutoresizingFlexibleLeftMargin|UIViewAutoresizingFlexibleRightMargin|
                          UIViewAutoresizingFlexibleTopMargin|UIViewAutoresizingFlexibleBottomMargin;
    ActiveLaunchCover=cover;
    cover.launchWindow.hidden=NO;
    // Hard cap even if beginDockLaunch is never called (handler
    // dropped it): otherwise the grey cover window stays forever
    // and presentInScene keeps returning YES without a deck.
    __weak LCOrbitDockLaunchCover *weakCover=cover;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(30*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(ActiveLaunchCover==weakCover)[weakCover stop];
    });
}

static UIImage *TaskIcon(NSDictionary *task) {
    NSString *folder=task[@"folder"];if(![folder isKindOfClass:NSString.class]||!folder.length)return nil;
    // Icon lookup reads files + Info.plist synchronously; doing it
    // for every card on every deck open delayed the entrance.
    // Cache by guest folder for the process lifetime.
    static NSCache<NSString *,UIImage *> *iconCache;
    static dispatch_once_t once;
    dispatch_once(&once,^{iconCache=[NSCache new];iconCache.countLimit=64;});
    UIImage *cached=[iconCache objectForKey:folder];
    if(cached)return cached;
    UIImage *found=nil;
    for(NSString *file in @[@"LCAppIconLight.png",@"LCAppIconDark.png"]) { UIImage *icon=[UIImage imageWithContentsOfFile:[folder stringByAppendingPathComponent:file]];if(icon){found=icon;break;} }
    if(found){[iconCache setObject:found forKey:folder];return found;}
    NSDictionary *info=[NSDictionary dictionaryWithContentsOfFile:[folder stringByAppendingPathComponent:@"Info.plist"]];
    id icons=info[@"CFBundleIcons"]?:info[@"CFBundleIcons~ipad"];id primary=[icons isKindOfClass:NSDictionary.class]?icons[@"CFBundlePrimaryIcon"]:nil;if(![primary isKindOfClass:NSDictionary.class])primary=nil;
    NSMutableArray *names=[NSMutableArray array];
    for(id name in @[primary[@"CFBundleIconName"]?:@"",info[@"CFBundleIconFile"]?:@""])if([name isKindOfClass:NSString.class]&&[name length])[names addObject:name];
    for(id files in @[primary[@"CFBundleIconFiles"]?:@[],info[@"CFBundleIconFiles"]?:@[]])if([files isKindOfClass:NSArray.class])for(id name in [files reverseObjectEnumerator])if([name isKindOfClass:NSString.class])[names addObject:name];
    NSBundle *bundle=[NSBundle bundleWithPath:folder];
    for(NSString *name in names) {
        UIImage *icon=nil;
        @try { if(bundle)icon=[UIImage imageNamed:name inBundle:bundle compatibleWithTraitCollection:nil]; } @catch(NSException *exception) {}
        if(icon){[iconCache setObject:icon forKey:folder];return icon;}
        NSString *base=name.stringByDeletingPathExtension;
        for(NSString *variant in @[name,[base stringByAppendingString:@"@3x.png"],[base stringByAppendingString:@"@2x.png"],[base stringByAppendingString:@".png"]]) { icon=[UIImage imageWithContentsOfFile:[folder stringByAppendingPathComponent:variant]];if(icon){[iconCache setObject:icon forKey:folder];return icon;} }
    }
    return nil;
}
@class LCOrbitTaskOverviewController;
// Card vertical-drag pan with Apple-switcher touch arbitration: the
// pages scroll pan must wait for this recognizer to fail, and the
// stock pan only evaluates shouldBegin after ~10pt of movement, so
// every horizontal swipe started with a dead zone and then jumped
// to catch the finger. Decide on the first ~6pt instead: horizontal
// dominance fails immediately (scroll tracks 1:1 from there),
// vertical dominance begins immediately (card follows the finger
// with no extra travel).
// This must subclass UIGestureRecognizer directly, NOT
// UIPanGestureRecognizer: the stock pan owns its state machine and
// ignores a manually assigned Failed state, so a horizontal swipe
// still Began the card pan and the scroll pan waiting on it never
// fired (deck could not slide left/right at all). A plain
// recognizer's state transitions are honoured, including the
// failure that releases the scroll pan.
@interface LCOrbitVerticalPanGestureRecognizer : UIGestureRecognizer
@property(nonatomic) CGPoint startPoint;
@property(nonatomic) CGPoint lastPoint;
@property(nonatomic) NSTimeInterval lastTime;
@property(nonatomic) CGPoint translation;
@property(nonatomic) CGPoint velocity;
@property(nonatomic) BOOL tracking;
- (CGPoint)translationInView:(UIView *)view;
- (CGPoint)velocityInView:(UIView *)view;
@end
@implementation LCOrbitVerticalPanGestureRecognizer
- (CGPoint)translationInView:(UIView *)view { return self.translation; }
- (CGPoint)velocityInView:(UIView *)view { return self.velocity; }
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [super touchesBegan:touches withEvent:event];
    if(self.tracking||touches.count!=1) {
        if(self.state==UIGestureRecognizerStatePossible)self.state=UIGestureRecognizerStateFailed;
        return;
    }
    UITouch *touch=touches.anyObject;
    self.startPoint=[touch locationInView:self.view.window];
    self.lastPoint=self.startPoint;
    self.lastTime=touch.timestamp;
    self.translation=CGPointZero;
    self.velocity=CGPointZero;
    self.tracking=YES;
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [super touchesMoved:touches withEvent:event];
    if(!self.tracking)return;
    UITouch *touch=touches.anyObject;
    CGPoint point=[touch locationInView:self.view.window];
    NSTimeInterval dt=touch.timestamp-self.lastTime;
    if(dt>0.001) {
        CGPoint instant=CGPointMake((point.x-self.lastPoint.x)/dt,(point.y-self.lastPoint.y)/dt);
        CGFloat alpha=1-exp(-dt/0.03); // time-constant EMA: same feel at 60/120Hz
        self.velocity=CGPointMake(self.velocity.x*(1-alpha)+instant.x*alpha,
                                  self.velocity.y*(1-alpha)+instant.y*alpha);
    }
    self.lastPoint=point;
    self.lastTime=touch.timestamp;
    self.translation=CGPointMake(point.x-self.startPoint.x,point.y-self.startPoint.y);
    if(self.state==UIGestureRecognizerStatePossible) {
        CGFloat dx=fabs(self.translation.x),dy=fabs(self.translation.y);
        if(dx>8&&dx>=dy)self.state=UIGestureRecognizerStateFailed;
        else if(dy>8&&dy>dx)self.state=UIGestureRecognizerStateBegan;
    } else if(self.state==UIGestureRecognizerStateBegan) {
        self.state=UIGestureRecognizerStateChanged;
    }
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [super touchesEnded:touches withEvent:event];
    if(!self.tracking)return;
    self.tracking=NO;
    // Final sample: update translation from the lift point and
    // decay velocity by the pause before lifting, so a held card
    // does not fling on stale velocity and the last flick counts.
    UITouch *touch=touches.anyObject;
    if(touch) {
        CGPoint point=[touch locationInView:self.view.window];
        self.translation=CGPointMake(point.x-self.startPoint.x,point.y-self.startPoint.y);
        NSTimeInterval gap=touch.timestamp-self.lastTime;
        if(gap>0.08) self.velocity=CGPointZero;
        else if(gap>0.05) { CGFloat k=exp(-gap/0.03); self.velocity=CGPointMake(self.velocity.x*k,self.velocity.y*k); }
    }
    if(self.state==UIGestureRecognizerStateBegan||self.state==UIGestureRecognizerStateChanged)
        self.state=UIGestureRecognizerStateEnded;
    else if(self.state==UIGestureRecognizerStatePossible)
        self.state=UIGestureRecognizerStateFailed;
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [super touchesCancelled:touches withEvent:event];
    if(!self.tracking)return;
    self.tracking=NO;
    if(self.state==UIGestureRecognizerStateBegan||self.state==UIGestureRecognizerStateChanged)
        self.state=UIGestureRecognizerStateCancelled;
    else if(self.state==UIGestureRecognizerStatePossible)
        self.state=UIGestureRecognizerStateFailed;
}
- (void)reset {
    self.tracking=NO;
    self.translation=CGPointZero;
    self.velocity=CGPointZero;
    [super reset];
}
@end
@interface LCOrbitTaskCard : UIView
@property(nonatomic,weak) LCOrbitTaskOverviewController *owner;
@property(nonatomic) NSUInteger index;
@property(nonatomic,strong) UIView *preview;
@property(nonatomic,strong) UIView *touchShield;
@property(nonatomic,strong) UIImageView *icon;
@property(nonatomic,strong) UIImageView *centerIcon;
@property(nonatomic,strong) UIView *staticPoster;
@property(nonatomic,strong) UIImageView *scrollPoster;
@property(nonatomic,strong) UIView *cachedPosterView;
@property(nonatomic) CGSize cachedPosterSize;
@property(nonatomic) BOOL scrollPosterReady, scrollPosterFailed, hasCachedPoster;
@property(nonatomic) NSUInteger scrollPosterAttempts;
@property(nonatomic,strong) UILabel *name;
@property(nonatomic,strong) UIImageView *lockBadge;
@property(nonatomic) BOOL locked;
@property(nonatomic) BOOL lockGestureActive;
@property(nonatomic,strong) LCOrbitTaskPlacement *placement;
@property(nonatomic) CGAffineTransform restingTransform;
@property(nonatomic) CGFloat posterScale;
@property(nonatomic) CGPoint posterOffset;
@property(nonatomic) BOOL posterMappingValid;
@end
@interface LCOrbitTaskOverviewController : UIViewController <UIScrollViewDelegate,UIGestureRecognizerDelegate>
@property(nonatomic,weak) UIWindowScene *hostScene;
@property(nonatomic,strong) NSArray<NSDictionary *> *tasks;
@property(nonatomic,copy) NSArray<NSDictionary *> *apps;
@property(nonatomic,copy) void (^launchHandler)(NSDictionary *app);
@property(nonatomic,copy) LCOrbitTaskDockIconProvider iconProvider;
@property(nonatomic) CGFloat dockIconSize;
@property(nonatomic) CGFloat dockBottomGap;
@property(nonatomic) BOOL gridPresentation;
@property(nonatomic) BOOL activePreviewOnly;
@property(nonatomic) BOOL initialDockVisible;
@property(nonatomic) NSUInteger cardsPerPage;
@property(nonatomic,strong) UIView *dock;
@property(nonatomic,strong) UIVisualEffectView *dockGlass;
@property(nonatomic,strong) UIView *backdrop;
@property(nonatomic,strong) NSMutableArray<UIView *> *hostBackdrops;
@property(nonatomic,strong) UILabel *emptyLabel;
@property(nonatomic,strong) UIScrollView *dockScroll;
@property(nonatomic,strong) UIButton *killAllButton;
@property(nonatomic,strong) UIImageView *focalLockBadge;
@property(nonatomic,strong) NSMutableArray<LCOrbitTaskPlacement *> *placements;
@property(nonatomic,strong) NSMutableArray<LCOrbitTaskCard *> *cards;
@property(nonatomic,strong) UIScrollView *pages;
@property(nonatomic,strong) CADisplayLink *displayLink;
@property(nonatomic,strong) UIViewPropertyAnimator *entranceAnimator, *transitionAnimator, *reboundAnimator, *returnAnimator;
@property(nonatomic) CGFloat pendingReturnVelocity;
@property(nonatomic) CGFloat pendingGlideTarget;
@property(nonatomic) BOOL hasPendingGlide;
@property(nonatomic,strong) CADisplayLink *glideLink;
@property(nonatomic) CGFloat glideTarget, glideVelocity;
@property(nonatomic) CFTimeInterval glideLastTime;
@property(nonatomic) CGRect sceneBounds;
@property(nonatomic) BOOL restoring, transitioning, scrollingDeck;
@property(nonatomic) CGRect laidOutBounds;
@property(nonatomic) UIEdgeInsets laidOutSafeInsets;
@property(nonatomic) CFTimeInterval lastValidation, presentedAt;
@property(nonatomic) CGFloat stride;
@property(nonatomic) NSUInteger selectedIndex;
@property(nonatomic,weak) LCOrbitTaskCard *draggingCard, *reboundingCard;
@property(nonatomic) CGFloat dragStartOffset;
@property(nonatomic) BOOL posterCaptureScheduled;
- (void)stopAndRestore;
- (void)stopAndRestoreActivatingWindow:(id)window;
- (void)animateDismissWithCompletion:(void(^)(void))completion;
- (void)animateReflowFromFrames:(NSDictionary<NSString *,NSValue *> *)frames;
- (void)finishEntrance;
- (void)stopRebound;
- (void)activateCard:(LCOrbitTaskCard *)card;
- (void)closeCard:(LCOrbitTaskCard *)card;
- (void)refreshLockStateForCard:(LCOrbitTaskCard *)card;
- (BOOL)isTaskLocked:(NSDictionary *)task;
- (void)syncKeepAliveForLockedTasks;
- (void)toggleLockForCard:(LCOrbitTaskCard *)card;
- (void)setLocked:(BOOL)locked forCard:(LCOrbitTaskCard *)card;
- (void)restorePlacementsForClose;
- (void)updateDeck;
- (void)scheduleScrollPosterCapture;
- (void)removeClosedTaskWithToken:(NSString *)token;
@end
@interface LCOrbitTaskDockButton : UIButton
@property(nonatomic,strong) UIView *artwork;
@end
@implementation LCOrbitTaskDockButton
- (void)layoutSubviews {
    [super layoutSubviews];
    self.artwork.center=CGPointMake(CGRectGetMidX(self.bounds),CGRectGetMidY(self.bounds));
}
@end
@interface LCOrbitTaskSwitcher ()
+ (BOOL)presentInScene:(UIWindowScene *)scene apps:(NSArray *)apps dockIconSize:(CGFloat)size
          iconProvider:(LCOrbitTaskDockIconProvider)provider launchHandler:(void (^)(NSDictionary *))handler
           focusToken:(NSString *)focusToken excludedToken:(NSString *)excludedToken
          restoredDock:(BOOL)restoredDock error:(NSError **)error;
@end
static LCOrbitTaskOverviewController *CurrentOverview;
static UIWindow *OverviewWindow;
static NSMutableSet<NSString *> *LockedTaskIdentities;
// Shared lock identity/store: the deck and the side-bar long-press menu
// (via +[LCOrbitTaskSwitcher isTaskLocked:/setTaskLocked:forTask:]) must
// read and write the exact same persisted set, or a lock set in one
// surface would be invisible (and kill-all-unsafe) in the other.
static NSString *TaskLockIdentity(NSDictionary *task) {
    NSString *path=task[@"path"], *folder=task[@"folder"];
    if(![path isKindOfClass:NSString.class]||!path.length||
       ![folder isKindOfClass:NSString.class]||!folder.length)return nil;
    return [NSString stringWithFormat:@"%@\n%@",path,folder];
}
static NSMutableSet<NSString *> *TaskLockedIdentities(void) {
    if(!LockedTaskIdentities) {
        LockedTaskIdentities=[NSMutableSet set];
        id stored=[[LCOrbitStorage preferences] objectForKey:@"LCFloatingMenu.lockedTaskApps"];
        if([stored isKindOfClass:NSArray.class]) {
            for(id identity in stored)
                if([identity isKindOfClass:NSString.class]&&[identity length])
                    [LockedTaskIdentities addObject:identity];
        }
    }
    return LockedTaskIdentities;
}
static void TaskSaveLockedIdentities(void) {
    LCOrbitPreferences *preferences=[LCOrbitStorage preferences];
    NSSet<NSString *> *current=TaskLockedIdentities();
    id stored=[preferences objectForKey:@"LCFloatingMenu.lockedTaskApps"];
    if([stored isKindOfClass:NSArray.class] &&
       [[NSSet setWithArray:stored] isEqualToSet:current]) return;
    [preferences setObject:[current allObjects]
                    forKey:@"LCFloatingMenu.lockedTaskApps"];
    [preferences synchronize];
}
static BOOL TaskIsLocked(NSDictionary *task) {
    NSString *identity=TaskLockIdentity(task);
    if(!identity)return NO;
    if([TaskLockedIdentities() containsObject:identity])return YES;
    NSArray<NSString *> *want=[identity componentsSeparatedByString:@"\n"];
    for(NSString *stored in TaskLockedIdentities()) {
        NSArray<NSString *> *parts=[stored componentsSeparatedByString:@"\n"];
        if(parts.count==3&&[parts[0] isEqual:want[0]]&&[parts[2] isEqual:want[1]])return YES;
    }
    return NO;
}
static void TaskSetLocked(BOOL locked,NSDictionary *task) {
    NSString *identity=TaskLockIdentity(task);
    if(!identity)return;
    NSArray<NSString *> *want=[identity componentsSeparatedByString:@"\n"];
    NSMutableSet<NSString *> *stale=[NSMutableSet set];
    for(NSString *stored in TaskLockedIdentities()) {
        NSArray<NSString *> *parts=[stored componentsSeparatedByString:@"\n"];
        if([stored isEqual:identity]||
           (parts.count==3&&[parts[0] isEqual:want[0]]&&[parts[2] isEqual:want[1]]))
            [stale addObject:stored];
    }
    [TaskLockedIdentities() minusSet:stale];
    if(locked)[TaskLockedIdentities() addObject:identity];
    TaskSaveLockedIdentities();
}
// Native app-icon mask: continuous (squircle) corners at 22.5% of
// the icon size, no border. The title icon previously used a plain
// circular 6pt radius on a 28pt icon, so its corners did not match
// the squircle baked into the host-generated icon artwork and a
// pale fringe showed at all four corners. A slight contentsRect
// overscan also crops any hairline edge baked into the artwork.
static void StyleTaskIcon(UIImageView *icon, CGFloat size) {
    icon.contentMode=UIViewContentModeScaleAspectFill;
    icon.backgroundColor=UIColor.clearColor;
    icon.opaque=NO;
    icon.clipsToBounds=YES;
    icon.layer.masksToBounds=YES;
    icon.layer.cornerRadius=size*.225;
    icon.layer.cornerCurve=kCACornerCurveContinuous;
    icon.layer.borderWidth=0;
    icon.layer.borderColor=UIColor.clearColor.CGColor;
    icon.layer.contentsRect=CGRectMake(.012,.012,.976,.976);
}
@implementation LCOrbitTaskCard
- (BOOL)accessibilityActivate { [self.owner activateCard:self];return YES; }
@end

@implementation LCOrbitTaskOverviewController
// Fit the full-size cached snapshot into the card preview with a
// transform scale (its content does not autoresize), clipped to
// the preview's rounded bounds so it can never overflow the card
// or cover a neighbour's title.
- (void)layoutCachedPosterForCard:(LCOrbitTaskCard *)card {
    UIView *poster=card.cachedPosterView;
    CGSize source=card.cachedPosterSize;
    CGRect bounds=card.preview.bounds;
    if(!poster||source.width<=0||source.height<=0||CGRectIsEmpty(bounds))return;
    if(!card.preview.clipsToBounds)card.preview.clipsToBounds=YES;
    if(!card.preview.layer.masksToBounds)card.preview.layer.masksToBounds=YES;
    if(!poster.clipsToBounds)poster.clipsToBounds=YES;
    if(!poster.layer.masksToBounds)poster.layer.masksToBounds=YES;
    if(poster.autoresizingMask!=UIViewAutoresizingNone)poster.autoresizingMask=UIViewAutoresizingNone;
    CGRect posterBounds=CGRectMake(0,0,source.width,source.height);
    if(!CGRectEqualToRect(poster.bounds,posterBounds))poster.bounds=posterBounds;
    CGPoint posterCenter=CGPointMake(CGRectGetMidX(bounds),CGRectGetMidY(bounds));
    if(!CGPointEqualToPoint(poster.center,posterCenter))poster.center=posterCenter;
    CGAffineTransform scale=CGAffineTransformMakeScale(bounds.size.width/source.width,
                                                       bounds.size.height/source.height);
    if(!CGAffineTransformEqualToTransform(poster.transform,scale))poster.transform=scale;
}
- (UIView *)dockArtworkForApp:(NSDictionary *)app size:(CGFloat)size current:(BOOL)current {
    UIView *artwork=self.iconProvider?self.iconProvider(app,size,current):nil;
    if(!artwork) {
        UIImageView *image=[[UIImageView alloc] initWithImage:TaskIcon(app)?:[UIImage systemImageNamed:@"app.fill"]];
        image.tintColor=UIColor.whiteColor;
        StyleTaskIcon(image,size);
        artwork=image;
    }
    artwork.frame=CGRectMake(0,0,size,size);
    artwork.userInteractionEnabled=NO;
    artwork.accessibilityElementsHidden=YES;
    return artwork;
}
- (void)viewDidLoad {
    [super viewDidLoad];self.view.backgroundColor=UIColor.clearColor;self.view.accessibilityViewIsModal=YES;
    self.pages=[LCOrbitScrollView new];self.pages.accessibilityIdentifier=@"orbit.task.pages";self.pages.delegate=self;self.pages.clipsToBounds=YES;self.pages.showsHorizontalScrollIndicator=NO;self.pages.decelerationRate=UIScrollViewDecelerationRateNormal;self.pages.directionalLockEnabled=YES;self.pages.bounces=YES;self.pages.alwaysBounceHorizontal=NO;self.pages.delaysContentTouches=NO;self.pages.canCancelContentTouches=YES;self.pages.contentInsetAdjustmentBehavior=UIScrollViewContentInsetAdjustmentNever;self.pages.contentInset=UIEdgeInsetsZero;self.pages.scrollIndicatorInsets=UIEdgeInsetsZero;[self.view addSubview:self.pages];
    if(!self.tasks.count) {
        UILabel *empty=[UILabel new];empty.accessibilityIdentifier=@"orbit.task.empty";empty.text=@"没有正在运行的 App";empty.textAlignment=NSTextAlignmentCenter;empty.font=[UIFont systemFontOfSize:15 weight:UIFontWeightMedium];empty.textColor=[UIColor.whiteColor colorWithAlphaComponent:.82];[self.view addSubview:empty];self.emptyLabel=empty;
    }
    if(self.apps.count) {
        // The icons must not live inside UIVisualEffectView.contentView. On
        // newer UIKit glass implementations its internal content tree can
        // change when the effect is animated to nil, leaving a visible rail
        // with no icon artwork. Keep glass and icons as sibling layers.
        self.dock=[UIView new];self.dock.accessibilityIdentifier=@"orbit.dock";self.dock.layer.cornerRadius=19;self.dock.layer.cornerCurve=kCACornerCurveContinuous;self.dock.clipsToBounds=YES;self.dock.layer.borderWidth=.5;self.dock.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.16].CGColor;[self.view addSubview:self.dock];
        self.dockGlass=[[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThinMaterialDark]];self.dockGlass.accessibilityIdentifier=@"orbit.dock.glass";self.dockGlass.userInteractionEnabled=NO;self.dockGlass.frame=self.dock.bounds;self.dockGlass.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;[self.dock addSubview:self.dockGlass];
        self.dockScroll=[LCOrbitScrollView new];self.dockScroll.accessibilityIdentifier=@"orbit.dock.scroll";self.dockScroll.delegate=self;self.dockScroll.showsHorizontalScrollIndicator=NO;self.dockScroll.showsVerticalScrollIndicator=NO;self.dockScroll.alwaysBounceHorizontal=YES;self.dockScroll.directionalLockEnabled=YES;self.dockScroll.decelerationRate=UIScrollViewDecelerationRateNormal;self.dockScroll.delaysContentTouches=NO;self.dockScroll.canCancelContentTouches=YES;self.dockScroll.contentInsetAdjustmentBehavior=UIScrollViewContentInsetAdjustmentNever;[self.dock addSubview:self.dockScroll];
        NSDictionary *active=nil;
        for(NSDictionary *task in self.tasks)if([task[@"active"] boolValue]){active=task;break;}
        for(NSUInteger index=0;index<self.apps.count;index++) {
            NSDictionary *app=self.apps[index];
            LCOrbitTaskDockButton *button=[LCOrbitTaskDockButton buttonWithType:UIButtonTypeCustom];
            button.tag=index;
            button.accessibilityIdentifier=[NSString stringWithFormat:@"orbit.dock.app.%lu",(unsigned long)index];
            button.accessibilityLabel=app[@"title"]?:@"App";
            button.artwork=[self dockArtworkForApp:app size:self.dockIconSize current:SameGuest(app,active)];
            button.accessibilityValue=button.artwork.accessibilityValue;
            [button addSubview:button.artwork];
            [button addTarget:self action:@selector(dockAppTapped:) forControlEvents:UIControlEventTouchUpInside];
            [self.dockScroll addSubview:button];
        }
    }
    // Slim dot build: no bottom Dock; one button exits every task and goes home.
    self.killAllButton=[UIButton buttonWithType:UIButtonTypeCustom];
    self.killAllButton.accessibilityIdentifier=@"orbit.task.kill-all";
    [self.killAllButton setTitle:@"一键退出" forState:UIControlStateNormal];
    [self.killAllButton setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    self.killAllButton.titleLabel.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    self.killAllButton.backgroundColor=UIColor.clearColor;
    self.killAllButton.layer.borderWidth=1.5;
    self.killAllButton.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.72].CGColor;
    self.killAllButton.layer.cornerRadius=22;
    self.killAllButton.layer.cornerCurve=kCACornerCurveContinuous;
    [self.killAllButton addTarget:self action:@selector(killAllTapped:) forControlEvents:UIControlEventTouchUpInside];
    [self.killAllButton addTarget:self action:@selector(pressDown:) forControlEvents:UIControlEventTouchDown];
    [self.killAllButton addTarget:self action:@selector(pressUp:) forControlEvents:UIControlEventTouchUpInside|UIControlEventTouchUpOutside|UIControlEventTouchCancel];
    [self.view addSubview:self.killAllButton];
    // One shared lock badge for the whole deck, positioned by updateDeck
    // over the focal card's title row. Per-card badges showed through the
    // focal card's transparent preview (live content is in a lower
    // window), so a locked neighbor looked like a second lock on the
    // current card. A single badge makes duplicates impossible.
    UIImageSymbolConfiguration *focalLockConfiguration=[UIImageSymbolConfiguration configurationWithPointSize:13 weight:UIImageSymbolWeightSemibold];
    self.focalLockBadge=[[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"lock.fill" withConfiguration:focalLockConfiguration]];
    self.focalLockBadge.accessibilityIdentifier=@"orbit.task.lock.focal";
    self.focalLockBadge.contentMode=UIViewContentModeCenter;
    self.focalLockBadge.tintColor=UIColor.whiteColor;
    // Circular badge shifted toward the icon (user request):
    // light rim only, no dark fill inside the circle.
    self.focalLockBadge.backgroundColor=UIColor.clearColor;
    self.focalLockBadge.layer.cornerRadius=12;
    self.focalLockBadge.layer.borderWidth=1;
    self.focalLockBadge.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.35].CGColor;
    self.focalLockBadge.clipsToBounds=YES;
    self.focalLockBadge.userInteractionEnabled=NO;
    self.focalLockBadge.hidden=YES;
    self.focalLockBadge.alpha=0;
    [self.view addSubview:self.focalLockBadge];
    [self setDockVisible:self.initialDockVisible];
    UITapGestureRecognizer *background=[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(backgroundTapped:)];background.delegate=self;[self.view addGestureRecognizer:background];
    self.cards=[NSMutableArray array];
    for(NSUInteger index=0;index<self.tasks.count;index++) {
        NSDictionary *task=self.tasks[index];UIViewController *controller=task[@"window"];NSString *token=task[@"token"];
        LCOrbitTaskCard *card=[LCOrbitTaskCard new];card.owner=self;card.index=index;card.accessibilityIdentifier=[@"orbit.task.card." stringByAppendingString:token];card.isAccessibilityElement=YES;card.accessibilityTraits=UIAccessibilityTraitButton;{NSString *t=[task[@"title"] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];card.accessibilityLabel=t.length?t:@"App";}[self.pages addSubview:card];[self.cards addObject:card];
        card.icon=[[UIImageView alloc] initWithImage:TaskIcon(task)?:[UIImage systemImageNamed:@"app.fill"]];card.icon.accessibilityIdentifier=[@"orbit.task.icon." stringByAppendingString:token];StyleTaskIcon(card.icon,28);card.icon.tintColor=UIColor.whiteColor;[card addSubview:card.icon];
        card.name=[UILabel new];card.name.text=card.accessibilityLabel;card.name.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];card.name.textColor=UIColor.whiteColor;card.name.numberOfLines=1;card.name.lineBreakMode=NSLineBreakByTruncatingTail;card.name.accessibilityIdentifier=[@"orbit.task.name." stringByAppendingString:token];[card addSubview:card.name];
        card.preview=[UIView new];card.preview.accessibilityIdentifier=[@"orbit.task.preview." stringByAppendingString:token];
        // Always-visible card base. A clear preview made the whole
        // card vanish whenever the cached snapshot was blank or
        // transparent (remote layer-host captures can be): only the
        // title row remained over the backdrop. A light grey base
        // with a rim guarantees a visible card body; a real poster
        // covers it, and on expand the corners square off with the
        // poster so there is no black flash (base is grey, not black).
        card.preview.backgroundColor=UIColor.clearColor;card.preview.opaque=NO;card.preview.clipsToBounds=YES;card.preview.layer.masksToBounds=YES;card.preview.layer.cornerRadius=36;card.preview.layer.cornerCurve=kCACornerCurveContinuous;card.preview.layer.borderWidth=.5;card.preview.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.20].CGColor;
        // Live App previews are already rounded and shadowed; an extra transparent
        // outline can draw across a neighboring card in the stacked switcher.
        [card addSubview:card.preview];
        // Native switcher cards are snapshot textures inside the
        // scrolling layer tree; the compositor moves them with the
        // scroll offset, no main-thread geometry chase. Our live
        // guest surfaces live in the host window, so during a
        // horizontal swipe we swap in a snapshot poster that rides
        // inside the card (GPU-scrolled, glued to the title) and
        // hide the live surface; on settle the live surface returns.
        card.scrollPoster=[UIImageView new];
        card.scrollPoster.contentMode=UIViewContentModeScaleToFill;
        card.scrollPoster.clipsToBounds=YES;
        card.scrollPoster.userInteractionEnabled=NO;
        card.scrollPoster.hidden=YES;
        card.scrollPoster.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        card.scrollPoster.accessibilityIdentifier=[@"orbit.task.scroll-poster." stringByAppendingString:token];
        [card.preview addSubview:card.scrollPoster];
        // Cached poster captured while the guest was last visible:
        // a background guest's live surface is blank white in the
        // deck, so the cached image is the card content (settled
        // and scrolling); the live view stays hidden under it.
        id cachedPoster=objc_getAssociatedObject(controller,@selector(orbit_cardPoster));
        if([cachedPoster isKindOfClass:UIView.class]) {
            // Snapshot-view poster retained while the guest was
            // visible: render-server composited remote content
            // inside the preview, clipped to the card. This is
            // the card content; the background live surface is
            // blank white and must stay hidden under it.
            NSValue *storedSize=objc_getAssociatedObject(cachedPoster,@selector(orbit_cardPosterSize));
            CGSize posterSize=[storedSize isKindOfClass:NSValue.class]?storedSize.CGSizeValue:((UIView *)cachedPoster).bounds.size;
            if(posterSize.width>0&&posterSize.height>0) {
                card.cachedPosterView=cachedPoster;
                card.cachedPosterSize=posterSize;
                card.cachedPosterView.userInteractionEnabled=NO;
                card.cachedPosterView.hidden=NO;
                card.cachedPosterView.alpha=1;
                card.cachedPosterView.layer.cornerRadius=36;
                [card.preview addSubview:card.cachedPosterView];
                [self layoutCachedPosterForCard:card];
                card.hasCachedPoster=YES;
            }
        } else if([cachedPoster isKindOfClass:UIImage.class]) {
            card.scrollPoster.image=cachedPoster;
            card.scrollPosterReady=YES;
            card.hasCachedPoster=YES;
        }
        LCOrbitTaskPlacement *placement=nil;for(LCOrbitTaskPlacement *candidate in self.placements)if(candidate.controller==controller)placement=candidate;
        if(placement) {
            card.placement=placement;
            if(!card.hasCachedPoster&&[task[@"active"] boolValue]&&!controller.view.hidden&&controller.view.alpha>.01&&!CGRectIsEmpty(controller.view.bounds)) {
                // The current app was never hidden, so no leave-time
                // poster exists for it: capture one now, while it is
                // still full-screen visible and before the backdrop
                // covers the live surface. Without it the focal
                // card was solid black and flashed on tap.
                // Freeze while visible (see CaptureCardPoster):
                // snapshot views go transparent after background,
                // so only a usable frozen image counts as content.
                // Try snapshot draw, direct layer render (remote
                // layer-host content), then hierarchy draw; on
                // total failure keep the clipped live surface.
                CGFloat scale=MIN(1.5,390.0/MAX(1,controller.view.bounds.size.width));
                UIGraphicsImageRendererFormat *format=[UIGraphicsImageRendererFormat defaultFormat];
                format.scale=scale;format.opaque=YES;
                UIGraphicsImageRenderer *renderer=[[UIGraphicsImageRenderer alloc] initWithSize:controller.view.bounds.size format:format];
                UIImage *image=nil;
                UIView *snapshot=[controller.view snapshotViewAfterScreenUpdates:YES];
                if(snapshot) {
                    __block BOOL drew=NO;
                    UIImage *candidate=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
                        drew=[snapshot drawViewHierarchyInRect:controller.view.bounds afterScreenUpdates:YES];
                    }];
                    if(drew&&[self scrollPosterImageUsable:candidate]) image=candidate;
                }
                if(!image) {
                    UIImage *candidate=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
                        [controller.view.layer renderInContext:context.CGContext];
                    }];
                    if([self scrollPosterImageUsable:candidate]) image=candidate;
                }
                if(!image) {
                    __block BOOL drew=NO;
                    UIImage *candidate=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
                        drew=[controller.view drawViewHierarchyInRect:controller.view.bounds afterScreenUpdates:YES];
                    }];
                    if(drew&&[self scrollPosterImageUsable:candidate]) image=candidate;
                }
                if(image) {
                    objc_setAssociatedObject(controller,@selector(orbit_cardPoster),image,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    card.scrollPoster.image=image;card.scrollPosterReady=YES;card.hasCachedPoster=YES;
                } else if(snapshot) {
                    // Image freeze cannot see remote pixels; retain
                    // the snapshot view as the card texture instead
                    // of falling back to the blank-white live view.
                    snapshot.userInteractionEnabled=NO;
                    snapshot.clipsToBounds=YES;
                    snapshot.hidden=NO;snapshot.alpha=1;
                    objc_setAssociatedObject(snapshot,@selector(orbit_cardPosterSize),
                        [NSValue valueWithCGSize:controller.view.bounds.size],OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    objc_setAssociatedObject(controller,@selector(orbit_cardPoster),snapshot,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    card.cachedPosterView=snapshot;
                    card.cachedPosterSize=controller.view.bounds.size;
                    [card.preview addSubview:card.cachedPosterView];
                    [self layoutCachedPosterForCard:card];
                    card.hasCachedPoster=YES;
                }
            }
            // Icon placeholder UNDER the posters, always: a real
            // opaque poster covers it, a blank/transparent snapshot
            // lets it show through on the card base, so the card is
            // never invisible. Previously it existed only when no
            // poster object existed, which is exactly the case that
            // rendered as title-only over the backdrop.
            card.centerIcon=[[UIImageView alloc] initWithImage:card.icon.image];
            card.centerIcon.accessibilityIdentifier=[@"orbit.task.center-icon." stringByAppendingString:token];
            card.centerIcon.tintColor=UIColor.whiteColor;
            StyleTaskIcon(card.centerIcon,80);
            // Placeholder only when there is no poster; the old
            // inverted flag showed the big icon over a transparent
            // poster and hid it exactly when the card was empty.
            [card.preview insertSubview:card.centerIcon atIndex:0];card.centerIcon.hidden=card.scrollPosterReady;
            if(card.hasCachedPoster){card.preview.backgroundColor=[UIColor colorWithWhite:.16 alpha:1];card.preview.opaque=YES;}
            // The real controller and view stay in the original window; the
            // transparent overview is the sole touch surface for gestures.
            placement.view.userInteractionEnabled=NO;placement.view.accessibilityElementsHidden=YES;
        } else {
            if(self.activePreviewOnly && !TaskUsesPiP(controller)) {
                // The overview lives in a *higher UIWindow*. Any opaque icon
                // card in it will cover the live scene regardless of card order.
                // Render static artwork beside the real scene instead, using
                // the same host-layer zPosition as all the live task previews.
                UIView *posterParent=self.placements.firstObject.parent ?: self.backdrop.superview;
                UIView *poster=[UIView new];
                poster.backgroundColor=[UIColor colorWithWhite:.16 alpha:1];
                poster.layer.cornerRadius=36;
                poster.layer.cornerCurve=kCACornerCurveContinuous;
                poster.clipsToBounds=YES;
                poster.layer.borderWidth=.5;
                poster.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.20].CGColor;
                poster.userInteractionEnabled=NO;
                poster.accessibilityIdentifier=[@"orbit.task.static-poster." stringByAppendingString:token];
                if(posterParent) {
                    [posterParent addSubview:poster];
                    card.staticPoster=poster;
                } else {
                    // Defensive fallback: no host available, so leave the icon
                    // card in the overview rather than showing an empty card.
                    [poster removeFromSuperview];
                    poster=card.preview;
                }
                if(poster==card.preview) {
                    poster.backgroundColor=[UIColor colorWithWhite:.16 alpha:1];
                    poster.layer.borderWidth=.5;
                    poster.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.20].CGColor;
                }
                card.centerIcon=[[UIImageView alloc] initWithImage:card.icon.image];
                card.centerIcon.accessibilityIdentifier=[@"orbit.task.center-icon." stringByAppendingString:token];
                card.centerIcon.tintColor=UIColor.whiteColor;
                StyleTaskIcon(card.centerIcon,80);
                // Icon in the preview, not the host-layer poster:
                // the opaque backdrop covers the poster, so an icon
                // inside it left a blank black card.
                [card.preview addSubview:card.centerIcon];
                card.accessibilityHint=@"静态图标预览，轻点切换到此 App";
            } else {
                card.preview.backgroundColor=[UIColor colorWithWhite:.16 alpha:1];
                card.preview.layer.borderWidth=.5;
                card.preview.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.20].CGColor;
                UIImageView *pip=[[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"pip.fill"]];
                pip.contentMode=UIViewContentModeScaleAspectFit;
                pip.tintColor=UIColor.whiteColor;
                pip.tag=12;
                pip.accessibilityIdentifier=[@"orbit.task.pip." stringByAppendingString:token];
                [card.preview addSubview:pip];card.accessibilityHint=@"此 App 的画面保留在画中画中";
            }
        }
        // The entire App-content rectangle belongs to task gestures, including
        // areas that depict buttons, lists, web views or a playing video.
        card.touchShield=[UIView new];card.touchShield.backgroundColor=UIColor.clearColor;card.touchShield.accessibilityIdentifier=[@"orbit.task.shield." stringByAppendingString:token];[card addSubview:card.touchShield];
        SEL opaqueHitTest=NSSelectorFromString(@"setHitTestsAsOpaque:");
        if([card.touchShield.layer respondsToSelector:opaqueHitTest])
            ((void(*)(id,SEL,BOOL))objc_msgSend)(card.touchShield.layer,opaqueHitTest,YES);
        UIImageSymbolConfiguration *lockConfiguration=[UIImageSymbolConfiguration configurationWithPointSize:14 weight:UIImageSymbolWeightSemibold];
        card.lockBadge=[[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"lock.fill" withConfiguration:lockConfiguration]];
        card.lockBadge.accessibilityIdentifier=[@"orbit.task.lock." stringByAppendingString:token];
        card.lockBadge.contentMode=UIViewContentModeCenter;
        card.lockBadge.tintColor=UIColor.whiteColor;
        card.lockBadge.backgroundColor=UIColor.clearColor;
        card.lockBadge.layer.cornerRadius=12;
        card.lockBadge.layer.borderWidth=1;
        card.lockBadge.layer.borderColor=[UIColor.whiteColor colorWithAlphaComponent:.35].CGColor;
        card.lockBadge.clipsToBounds=YES;
        card.lockBadge.userInteractionEnabled=NO;
        card.lockBadge.hidden=YES;
        card.lockBadge.alpha=0;
        [card addSubview:card.lockBadge];
        UITapGestureRecognizer *tap=[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(cardTapped:)];tap.delegate=self;[card addGestureRecognizer:tap];
        LCOrbitVerticalPanGestureRecognizer *pan=[[LCOrbitVerticalPanGestureRecognizer alloc] initWithTarget:self action:@selector(cardPanned:)];pan.delegate=self;[card addGestureRecognizer:pan];[tap requireGestureRecognizerToFail:pan];[self.pages.panGestureRecognizer requireGestureRecognizerToFail:pan];
        UILongPressGestureRecognizer *longPress=[[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(cardLongPressed:)];
        longPress.delegate=self;
        longPress.minimumPressDuration=.65;
        longPress.allowableMovement=14;
        longPress.cancelsTouchesInView=YES;
        [card addGestureRecognizer:longPress];
        [tap requireGestureRecognizerToFail:longPress];
        [self refreshLockStateForCard:card];
    }
    [self syncKeepAliveForLockedTasks];
    NSNotificationCenter *notifications=NSNotificationCenter.defaultCenter;
    for(NSString *name in @[UIApplicationWillResignActiveNotification,UIApplicationDidEnterBackgroundNotification,LCOrbitMultitaskConfigurationChangedNotification]) [notifications addObserver:self selector:@selector(applicationChanged:) name:name object:nil];
    for(NSString *name in @[UISceneWillDeactivateNotification,UISceneDidEnterBackgroundNotification,UISceneDidDisconnectNotification]) [notifications addObserver:self selector:@selector(applicationChanged:) name:name object:self.hostScene];
    // A deck that somehow survived resign/background (missed
    // notification) is stale on return: dismiss it instead of
    // leaving grey cards over the host with dead placements.
    [notifications addObserver:self selector:@selector(applicationChanged:) name:UIApplicationDidBecomeActiveNotification object:nil];
    [notifications addObserver:self selector:@selector(applicationChanged:) name:UISceneDidActivateNotification object:self.hostScene];
    self.displayLink=[CADisplayLink displayLinkWithTarget:self selector:@selector(validateTasks:)];self.displayLink.preferredFramesPerSecond=1;[self.displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)installBackdrop {
    // Native layering: backdrop behind the cards, card content
    // above it, in ONE tree. Our live guest surfaces live in the
    // host window and the deck chrome in an overlay window, so an
    // opaque overlay backdrop necessarily covered every live card
    // (grey base + icon only, grey flash on expand). Put the base
    // in the host hierarchy instead: above every guest branch
    // (full-screen overflow covered), below the scaled placements
    // (live card content visible through the transparent preview).
    // Solid colour, not blur: blur samples live guests per frame
    // and flickers. Empty deck keeps an overlay base.
    self.hostBackdrops=[NSMutableArray array];
    NSMutableSet<UIView *> *parents=[NSMutableSet set];
    for(LCOrbitTaskPlacement *placement in self.placements)
        if(placement.parent)[parents addObject:placement.parent];
    for(UIView *parent in parents) {
        UIView *backdrop=[UIView new];
        backdrop.accessibilityIdentifier=@"orbit.task.backdrop";
        backdrop.userInteractionEnabled=NO;
        backdrop.opaque=YES;
        backdrop.backgroundColor=[UIColor colorWithWhite:.07 alpha:1];
        backdrop.frame=parent.bounds;
        if(CGRectIsEmpty(backdrop.frame))backdrop.frame=self.sceneBounds;
        backdrop.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        [parent addSubview:backdrop];
        [self.hostBackdrops addObject:backdrop];
    }
    // Placements + shadows back above the base, deck order kept
    // by updateDeck zPositions.
    for(LCOrbitTaskPlacement *placement in self.placements) {
        if(placement.shadow.superview==placement.parent)
            [placement.parent bringSubviewToFront:placement.shadow];
        [placement.parent bringSubviewToFront:placement.view];
    }
    if(!self.hostBackdrops.count) {
        UIView *backdrop=[UIView new];
        backdrop.accessibilityIdentifier=@"orbit.task.backdrop";
        backdrop.userInteractionEnabled=NO;
        backdrop.opaque=YES;
        backdrop.backgroundColor=[UIColor colorWithWhite:.07 alpha:1];
        backdrop.frame=self.view.bounds;
        if(CGRectIsEmpty(backdrop.frame))backdrop.frame=self.sceneBounds;
        backdrop.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        [self.view insertSubview:backdrop atIndex:0];
        self.backdrop=backdrop;
    }
}
- (void)setBackdropAlpha:(CGFloat)alpha {
    self.backdrop.alpha=alpha;
    for(UIView *backdrop in self.hostBackdrops)backdrop.alpha=alpha;
}
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];if(self.restoring||self.transitioning||self.draggingCard||self.scrollingDeck||self.pages.dragging||self.pages.decelerating)return;
    CGRect bounds=self.view.bounds;
    // UIKit can request layout while the scroll view follows a finger. Do not
    // reassign its frame/offset for unchanged geometry.
    UIEdgeInsets safe=self.view.safeAreaInsets;
    if(CGRectEqualToRect(bounds,self.laidOutBounds)&&UIEdgeInsetsEqualToEdgeInsets(safe,self.laidOutSafeInsets))return;self.laidOutBounds=bounds;self.laidOutSafeInsets=safe;
    CGFloat width=bounds.size.width,height=bounds.size.height;
    // Keep an actual 8pt inset around the artwork, even at maximum size.
    // A fixed 56pt cap previously made larger icons hug the glass border.
    CGFloat dockHeight=MAX(54,ceil(self.dockIconSize)+16);
    CGFloat dockTop=MAX(safe.top+12,height-safe.bottom-dockHeight-self.dockBottomGap);
    if(self.dock) {
        CGFloat x=14,buttonWidth=MAX(44,self.dockIconSize);
        for(LCOrbitTaskDockButton *button in self.dockScroll.subviews) {
            if(![button isKindOfClass:LCOrbitTaskDockButton.class])continue;
            button.frame=CGRectMake(x,8,buttonWidth,dockHeight-16);
            x+=buttonWidth+10;
        }
        CGFloat dockContentWidth=x+4;
        CGFloat dockWidth=MIN(width-safe.left-safe.right-28,dockContentWidth);
        // The entrance animation initially translates the Dock by 32pt. Setting
        // frame while transformed bakes that translation into its base position;
        // clearing the transform then lifts the visible Dock above its target.
        // bounds + center describe the untransformed geometry in both states.
        self.dock.bounds=CGRectMake(0,0,dockWidth,dockHeight);
        self.dock.center=CGPointMake(width*.5,dockTop+dockHeight*.5);
        self.dockScroll.frame=self.dock.bounds;
        self.dockScroll.contentSize=CGSizeMake(dockContentWidth,dockHeight);
    }
    // Reserve a visible 28pt gutter above the Dock, even in a dense deck.
    CGFloat killHeight=44;
    CGFloat killTop=height-safe.bottom-killHeight-14;
    if(self.killAllButton) {
        CGFloat killWidth=MIN(128,width-safe.left-safe.right-48);
        self.killAllButton.frame=CGRectMake((width-killWidth)*.5,killTop,killWidth,killHeight);
        [self.view bringSubviewToFront:self.killAllButton];
    }
    CGFloat cardBottom=killTop-20;
    CGFloat availableHeight=MAX(35,cardBottom-safe.top);
    self.emptyLabel.frame=CGRectMake(0,safe.top,width,availableHeight);
    NSUInteger columns=self.gridPresentation?(width>height?3:2):1;
    self.cardsPerPage=self.gridPresentation?columns*2:1;
    CGFloat gridInset=MAX(safe.left,safe.right)+16;
    CGFloat cellWidth=(width-2*gridInset)/columns;
    CGFloat cellHeight=availableHeight/2;
    CGFloat previewHeight=self.gridPresentation?MAX(1,cellHeight-46):MAX(1,MIN(height*.68,availableHeight-40));
    CGFloat maxCardWidth=self.gridPresentation?MAX(1,cellWidth-12):(width>height?previewHeight*1.46:width*.70);
    // The +6% portrait shift only makes room for older cards peeking
    // from behind on the left. With a single card there is no stack,
    // so center it exactly instead of leaving it right of center.
    CGFloat deckCenterX=width/2+((width>height||self.cards.count<=1)?0:width*.06);
    NSUInteger selectedIndex=self.selectedIndex;
    NSUInteger lastPage=self.cards.count?(self.cards.count-1)/self.cardsPerPage:0;
    self.pages.frame=bounds;
    self.stride=self.gridPresentation?width:width*.60;
    self.pages.contentSize=CGSizeMake(width+self.stride*lastPage,height);
    for(NSUInteger index=0;index<self.cards.count;index++) {
        LCOrbitTaskCard *card=self.cards[index];
        CGSize source=card.placement.view.bounds.size;
        CGFloat aspect=source.height>0&&source.width>0?source.width/source.height:maxCardWidth/previewHeight;
        CGFloat cardWidth=MIN(maxCardWidth,previewHeight*aspect),cardHeight=MIN(previewHeight,maxCardWidth/aspect);
        NSUInteger slot=index%self.cardsPerPage;
        CGFloat centerX=self.gridPresentation?gridInset+(slot%columns+.5)*cellWidth:deckCenterX;
        CGFloat centerY=safe.top+(self.gridPresentation?(slot/columns+.5)*cellHeight:availableHeight*.52);
        // The preview begins 34pt below the card top, so its bottom is
        // centerY + 17 + cardHeight/2. Account for the deck's 1.018x
        // scale to keep even a non-focused card clear of the Dock.
        CGFloat maxDeckScale=1.018;
        centerY=MIN(centerY,cardBottom-maxDeckScale*(17+cardHeight*.5));
        card.transform=CGAffineTransformIdentity;
        card.bounds=CGRectMake(0,0,cardWidth,cardHeight+34);
        card.center=CGPointMake(centerX+(index/self.cardsPerPage)*self.stride,centerY);
        card.preview.frame=CGRectMake(0,34,cardWidth,cardHeight);card.touchShield.frame=card.preview.frame;card.scrollPoster.frame=card.preview.bounds;card.preview.layer.cornerRadius=36;
        [self layoutCachedPosterForCard:card];
        card.lockBadge.hidden=YES;
        card.lockBadge.alpha=0;
        [card.preview viewWithTag:12].frame=CGRectMake((cardWidth-54)/2,(cardHeight-54)/2,54,54);
        if(card.centerIcon && card.centerIcon.superview==card.preview) {
            CGFloat iconSize=MIN(94,MAX(44,MIN(cardWidth,cardHeight)*.30));
            card.centerIcon.frame=CGRectMake((cardWidth-iconSize)*.5,(cardHeight-iconSize)*.5,iconSize,iconSize);
            card.centerIcon.layer.cornerRadius=iconSize*.225;
        }
    }
    self.selectedIndex=selectedIndex;
    self.pages.contentOffset=CGPointMake((selectedIndex/self.cardsPerPage)*self.stride,0);
    [self updateDeck];
    [self updateLiveGeometry];
    [self scheduleScrollPosterCapture];
}

- (BOOL)scrollPosterImageUsable:(UIImage *)image {
    CGImageRef cg=image.CGImage;
    if(!cg)return NO;
    // Reject blank captures. Guest content lives in a remote
    // CALayerHost that hierarchy drawing cannot see, so a failed
    // capture is the hosting view's plain background -- solid
    // WHITE for most guests, not transparent/black. The old check
    // (mean>24) waved solid white through and every card went
    // blank-white during fast swipes. A real app surface, even a
    // mostly-white page with text, has clear luminance variance
    // when downsampled; a uniform fill has ~none. Require real
    // variance AND a meaningful share of pixels away from the
    // mean, whatever the fill colour. Rejected cards keep the
    // live surface during swipes instead of showing blank.
    enum { W=24,H=48 };
    unsigned char px[W*H*4]={0};
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(px,W,H,8,W*4,space,kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if(!ctx)return NO;
    CGContextDrawImage(ctx,CGRectMake(0,0,W,H),cg);
    CGContextRelease(ctx);
    double alpha=0,mean=0,var=0;int n=W*H,away=0;
    for(int i=0;i<n;i++){alpha+=px[i*4+3];mean+=(px[i*4]+px[i*4+1]+px[i*4+2])/3.0;}
    alpha/=n;mean/=n;
    for(int i=0;i<n;i++){double v=(px[i*4]+px[i*4+1]+px[i*4+2])/3.0-mean;var+=v*v;if(fabs(v)>24)away++;}
    var/=n;
    return alpha>200&&var>40&&away>n/33;
}
- (void)scheduleScrollPosterCapture {
    if(self.posterCaptureScheduled||self.restoring||!self.cards.count)return;
    BOOL needed=NO;
    for(LCOrbitTaskCard *card in self.cards)
        if(card.placement&&!card.hasCachedPoster&&!card.scrollPosterReady&&!card.scrollPosterFailed){needed=YES;break;}
    if(!needed)return;
    self.posterCaptureScheduled=YES;
    __weak typeof(self) weakSelf=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.12*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        LCOrbitTaskOverviewController *owner=weakSelf;
        if(!owner)return;
        owner.posterCaptureScheduled=NO;
        if(owner.restoring||CurrentOverview!=owner)return;
        // Never capture mid-gesture/animation: one hierarchy draw is
        // a few ms and must not land inside the swipe it speeds up.
        if(owner.scrollingDeck||owner.pages.dragging||owner.pages.decelerating||
           owner.draggingCard||owner.reboundingCard||owner.transitioning||
           owner.entranceAnimator.state==UIViewAnimatingStateActive){
            [owner scheduleScrollPosterCapture];
            return;
        }
        // Focal card first, then nearest neighbours: the cards a
        // swipe reaches first get posters first.
        LCOrbitTaskCard *target=nil;NSInteger best=NSIntegerMax;
        for(LCOrbitTaskCard *card in owner.cards) {
            if(!card.placement||card.hasCachedPoster||card.scrollPosterReady||card.scrollPosterFailed)continue;
            if(CGRectIsEmpty(card.preview.bounds))continue;
            NSInteger d=labs((NSInteger)card.index-(NSInteger)owner.selectedIndex);
            if(d<best){best=d;target=card;}
        }
        if(!target)return;
        CGRect rect=target.preview.bounds;
        UIGraphicsImageRendererFormat *format=[UIGraphicsImageRendererFormat defaultFormat];
        format.scale=1.5;format.opaque=NO;
        UIGraphicsImageRenderer *renderer=[[UIGraphicsImageRenderer alloc] initWithSize:rect.size format:format];
        UIView *source=target.placement.view;
        // Guest pixels live in a remote CALayerHost: plain hierarchy
        // drawing only sees the hosting view's background (blank
        // white). A UIKit snapshot view is composited by the render
        // server and can include the remote surface; draw that
        // instead, falling back to the hierarchy itself. Either
        // way the strict usable check above decides -- a blank
        // result never replaces the live surface.
        UIView *snapshot=[source snapshotViewAfterScreenUpdates:YES];
        UIView *drawSource=snapshot?:source;
        __block BOOL drew=NO;
        UIImage *image=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
            drew=[drawSource drawViewHierarchyInRect:rect afterScreenUpdates:YES];
        }];
        if(!(drew&&[owner scrollPosterImageUsable:image])) {
            // Direct layer render reaches remote layer-host
            // content hierarchy drawing misses; usable check
            // still decides, blank never replaces the live card.
            // Source is full-size, card rect is scaled: render
            // with the same scale the placement transform uses.
            CGSize sourceSize=source.bounds.size;
            if(sourceSize.width>0&&sourceSize.height>0) {
                UIImage *candidate=[renderer imageWithActions:^(UIGraphicsImageRendererContext *context){
                    CGContextScaleCTM(context.CGContext,rect.size.width/sourceSize.width,rect.size.height/sourceSize.height);
                    [source.layer renderInContext:context.CGContext];
                }];
                if([owner scrollPosterImageUsable:candidate]){image=candidate;drew=YES;}
            }
        }
        target.scrollPosterAttempts++;
        if(drew&&[owner scrollPosterImageUsable:image]) {
            target.scrollPoster.image=image;
            target.scrollPosterReady=YES;
            // Promote to the settled card content (updateLiveGeometry
            // shows it outside scrolling too) and drop the icon
            // placeholder, so the card is never blank black.
            target.hasCachedPoster=YES;
            target.centerIcon.hidden=YES;
            [owner updateLiveGeometry];
        } else if(target.scrollPosterAttempts<2) {
            // First capture may land before the guest surface has
            // committed a frame; retry once shortly, live surface
            // meanwhile. Truly uncapturable cards then fail over
            // to the live path for this deck session.
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.8*NSEC_PER_SEC)),
                           dispatch_get_main_queue(),^{[owner scheduleScrollPosterCapture];});
            return;
        } else {
            target.scrollPosterFailed=YES;
        }
        [owner scheduleScrollPosterCapture];
    });
}
- (BOOL)cardInScrollWindow:(LCOrbitTaskCard *)card pagePosition:(CGFloat)pagePosition {
    if(self.gridPresentation)return YES;
    // Native deck geometry: cards more than ~3 behind the focal card
    // are fully covered by the compressed stack, and cards 2+ ahead
    // are offscreen. Updating (and compositing) every live guest
    // surface each scroll frame is the main swipe hitch, and a stale
    // far card left at its last position reads as a ghost trail.
    // Keep a generous window; outside it the card and its live
    // surface are hidden until they re-enter or the deck settles.
    NSInteger index=(NSInteger)card.index;
    // Each in-window card composites a full live guest surface
    // (scaled, corner-clipped) on every scroll frame. Older cards
    // beyond -4 peek out by only a few points at the left edge and
    // newer cards beyond +2 are offscreen, so keep the live window
    // tight; settled updates restore every card.
    return index>=(NSInteger)floor(pagePosition)-4&&index<=(NSInteger)ceil(pagePosition)+2;
}
- (CGRect)overviewPreviewRectForCard:(LCOrbitTaskCard *)card {
    // Preview rect in overview-view coordinates by arithmetic. The
    // preview center sits 17pt below the card center; the card
    // transform is scale+translation only (deck, pan, entrance).
    CGAffineTransform t=card.transform;
    CGPoint center=CGPointMake(card.center.x+17*t.c+t.tx-self.pages.contentOffset.x+self.pages.frame.origin.x,
                               card.center.y+17*t.d+t.ty-self.pages.contentOffset.y+self.pages.frame.origin.y);
    CGSize size=CGSizeMake(card.preview.bounds.size.width*fabs(t.a),
                           card.preview.bounds.size.height*fabs(t.d));
    return CGRectMake(center.x-size.width*.5,center.y-size.height*.5,size.width,size.height);
}
- (void)placeShadowForCard:(LCOrbitTaskCard *)card
                 placement:(LCOrbitTaskPlacement *)placement
              overviewRect:(CGRect)overviewRect
                    factor:(CGFloat)factor {
    // One shadow for the deck, on the focal card only, crossfading
    // to the incoming card as the deck moves (factor 1 at the focal
    // page, 0 a full page away). Showing every card's shadow at
    // once stacked a dozen offset shadows behind the compressed
    // older cards -- the dark ghost halo around the deck -- and
    // hiding them all while swiping made the shadow pop back in
    // on settle. The focal shadow now tracks continuously through
    // the swipe (poster or live), so nothing appears or vanishes.
    if(!placement||factor<=.01||card.hidden) {
        if(placement)TaskSetHidden(placement.shadow,YES);
        return;
    }
    CGRect frame;
    if(placement.parentMappingValid) {
        CGFloat k=placement.parentScale;
        CGPoint center=CGPointMake(CGRectGetMidX(overviewRect)*k+placement.parentOffset.x,
                                   CGRectGetMidY(overviewRect)*k+placement.parentOffset.y);
        CGSize size=CGSizeMake(overviewRect.size.width*k,overviewRect.size.height*k);
        frame=CGRectMake(center.x-size.width*.5,center.y-size.height*.5,size.width,size.height);
    } else {
        frame=[card.preview convertRect:card.preview.bounds toView:placement.parent];
        if(!CGRectIsEmpty(frame)&&overviewRect.size.width>0) {
            placement.parentScale=frame.size.width/overviewRect.size.width;
            placement.parentOffset=CGPointMake(CGRectGetMidX(frame)-CGRectGetMidX(overviewRect)*placement.parentScale,
                                               CGRectGetMidY(frame)-CGRectGetMidY(overviewRect)*placement.parentScale);
            placement.parentMappingValid=YES;
        }
    }
    CGSize source=placement.view.bounds.size;
    if(source.width<=0||source.height<=0||CGRectIsEmpty(frame)) {
        TaskSetHidden(placement.shadow,YES);
        return;
    }
    CGFloat sx=frame.size.width/source.width,sy=frame.size.height/source.height;
    CGFloat radius=card.preview.layer.cornerRadius/MAX(.01,sx)*fabs(card.transform.a);
    CGRect shadowBounds=(CGRect){CGPointZero,source};
    if(!CGRectEqualToRect(placement.shadow.bounds,shadowBounds)||fabs(placement.shadowRadius-radius)>.5) {
        placement.shadow.bounds=shadowBounds;
        placement.shadowRadius=radius;
        placement.shadow.layer.shadowPath=[UIBezierPath bezierPathWithRoundedRect:shadowBounds cornerRadius:radius].CGPath;
    }
    CGAffineTransform shadowTransform=CGAffineTransformMakeScale(sx,sy);
    if(!CGAffineTransformEqualToTransform(placement.shadow.transform,shadowTransform))
        placement.shadow.transform=shadowTransform;
    CGPoint shadowCenter=CGPointMake(CGRectGetMidX(frame),CGRectGetMidY(frame));
    if(!CGPointEqualToPoint(placement.shadow.center,shadowCenter))
        placement.shadow.center=shadowCenter;
    CGFloat shadowZ=placement.view.layer.zPosition-.01;
    if(placement.shadow.layer.zPosition!=shadowZ)
        placement.shadow.layer.zPosition=shadowZ;
    TaskSetHidden(placement.shadow,NO);
    TaskSetAlpha(placement.shadow,card.alpha*factor);
}
- (void)updateLiveGeometry {
    if(self.restoring)return;
    BOOL scrolling=self.scrollingDeck||self.pages.dragging||self.pages.decelerating;
    CGFloat pagePosition=self.stride>0?self.pages.contentOffset.x/self.stride:0;
    // A vertical card drag / rebound moves exactly one card; every
    // other live surface is already in place. Re-placing the whole
    // deck on each pan event was pure main-thread cost per frame.
    LCOrbitTaskCard *onlyCard=self.draggingCard?:self.reboundingCard;
    for(LCOrbitTaskCard *card in self.cards) {
        if(onlyCard&&card!=onlyCard)continue;
        if(scrolling&&![self cardInScrollWindow:card pagePosition:pagePosition]) {
            // Fully occluded/offscreen: hide instead of leaving the
            // live surface at a stale position (ghosting) and stop
            // paying its compositing cost while swiping.
            TaskSetHidden(card,YES);
            TaskSetHidden(card.staticPoster,YES);
            TaskSetHidden(card.scrollPoster,YES);
            TaskSetHidden(card.cachedPosterView,YES);
            if(card.placement) {
                TaskSetHidden(card.placement.view,YES);
                TaskSetHidden(card.placement.shadow,YES);
            }
            continue;
        }
        if(scrolling)TaskSetHidden(card,NO);
        CGRect overviewRect=[self overviewPreviewRectForCard:card];
        if(card.staticPoster) {
            UIView *poster=card.staticPoster;
            CGRect frame;
            if(scrolling&&card.posterMappingValid) {
                CGFloat k=card.posterScale;
                CGPoint center=CGPointMake(CGRectGetMidX(overviewRect)*k+card.posterOffset.x,
                                           CGRectGetMidY(overviewRect)*k+card.posterOffset.y);
                CGSize size=CGSizeMake(overviewRect.size.width*k,overviewRect.size.height*k);
                frame=CGRectMake(center.x-size.width*.5,center.y-size.height*.5,size.width,size.height);
            } else {
                frame=[card.preview convertRect:card.preview.bounds toView:poster.superview];
                if(!CGRectIsEmpty(frame)&&overviewRect.size.width>0) {
                    card.posterScale=frame.size.width/overviewRect.size.width;
                    card.posterOffset=CGPointMake(CGRectGetMidX(frame)-CGRectGetMidX(overviewRect)*card.posterScale,
                                                  CGRectGetMidY(frame)-CGRectGetMidY(overviewRect)*card.posterScale);
                    card.posterMappingValid=YES;
                }
            }
            if(!CGRectIsEmpty(frame) && isfinite(frame.origin.x) && isfinite(frame.origin.y)
               && isfinite(frame.size.width) && isfinite(frame.size.height)) {
                TaskSetFrame(poster,frame);
                CGFloat posterRadius=card.preview.layer.cornerRadius*fabs(card.transform.a);
                if(fabs(poster.layer.cornerRadius-posterRadius)>.01)
                    poster.layer.cornerRadius=posterRadius;
                if(!scrolling && card.centerIcon.superview==poster) {
                    CGFloat iconSize=MIN(94,MAX(44,MIN(frame.size.width,frame.size.height)*.30));
                    TaskSetFrame(card.centerIcon,CGRectMake((frame.size.width-iconSize)*.5,
                                                     (frame.size.height-iconSize)*.5,
                                                     iconSize,iconSize));
                    if(fabs(card.centerIcon.layer.cornerRadius-iconSize*.225)>.01)
                        card.centerIcon.layer.cornerRadius=iconSize*.225;
                }
            }
            TaskSetAlpha(poster,card.alpha*card.preview.alpha);
            TaskSetHidden(poster,card.hidden||card.preview.hidden);
        }
        LCOrbitTaskPlacement *placement=card.placement;
        if(!placement)continue;
        CGFloat shadowFactor=(self.gridPresentation||onlyCard)?1:MAX(0,1-fabs((CGFloat)card.index-pagePosition));
        // Native deck content is a retained snapshot texture in
        // the card, not the live scene: a background guest's live
        // remote surface renders blank white and, living in the
        // host window, chases the overlay card geometry (overflow
        // past the card, ghosting). Cards with a cached poster
        // show it inside the preview (clipped, GPU-scrolled with
        // the title, no per-frame live compositing) and hide the
        // live surface; only poster-less cards use the live view,
        // clipped to the card rect below.
        if(card.hasCachedPoster&&(card.cachedPosterView||card.scrollPosterReady)) {
            if(!scrolling&&!onlyCard)[self layoutCachedPosterForCard:card];
            TaskSetHidden(card.cachedPosterView,NO);
            TaskSetAlpha(card.cachedPosterView,1);
            TaskSetHidden(card.scrollPoster,!card.scrollPosterReady);
            if(card.scrollPosterReady&&card.scrollPoster.hidden==NO&&!CGRectEqualToRect(card.scrollPoster.frame,card.preview.bounds))
                TaskSetFrame(card.scrollPoster,card.preview.bounds);
            TaskSetHidden(placement.view,YES);
            [self placeShadowForCard:card placement:placement overviewRect:overviewRect factor:shadowFactor];
            continue;
        }
        TaskSetHidden(card.cachedPosterView,YES);
        TaskSetHidden(card.scrollPoster,YES);
        // No poster yet: a background guest's live remote surface
        // renders blank WHITE in the deck (the all-white card).
        // Native hierarchy keeps card content inside the preview;
        // until a poster exists show the dark card base with the
        // centre icon and keep the live surface hidden. Selecting
        // the card re-shows the live view on expand.
        if(card.preview.backgroundColor==UIColor.clearColor||!card.preview.opaque){
            card.preview.backgroundColor=[UIColor colorWithWhite:.16 alpha:1];card.preview.opaque=YES;
        }
        TaskSetHidden(card.centerIcon,NO);
        TaskSetHidden(placement.view,YES);
        [self placeShadowForCard:card placement:placement overviewRect:overviewRect factor:shadowFactor];
        continue;
    }
}
- (void)updateDeck {
    if(self.restoring||self.transitioning||!self.stride||!self.cards.count)return;
    CGFloat pagePosition=self.pages.contentOffset.x/self.stride;
    // During scrolling, skip visual updates for cards beyond the visible
    // page and its immediate neighbors. They catch up on entering the range.
    BOOL scrolling=self.scrollingDeck||self.pages.dragging||self.pages.decelerating;
    // Viewport-intersection culling was not enough: every older card
    // peeks into the viewport as a compressed strip, so all of them
    // were re-transformed each frame. Cull by deck position instead
    // (see cardInScrollWindow); far cards are hidden by
    // updateLiveGeometry and restored on the settled update.
    for(LCOrbitTaskCard *card in self.cards) {
        if(scrolling&&![self cardInScrollWindow:card pagePosition:pagePosition])continue;
        if(!scrolling&&!self.draggingCard&&!self.reboundingCard)TaskSetHidden(card,NO);
        card.restingTransform=CGAffineTransformIdentity;
        if(!self.gridPresentation) {
            CGFloat distance=(CGFloat)card.index-pagePosition;
            CGFloat pageX=distance*self.stride;
            // Native iOS deck is asymmetric and index increases with
            // recency (oldest left, current app rightmost): older
            // cards (distance<0) compress into a stack behind the
            // focal card, peeking out on the left; newer cards
            // (distance>0) keep the full stride and sit in front, so
            // the newer card's left edge overlaps the focal card's
            // right side exactly as in the system switcher. At entry
            // the current app is focal with nothing to its right.
            // Older cards compress behind the focal card: the
            // first peeks out by ~10% of the width on the left,
            // each further card by ~3.5% more (the fourth is
            // down to a few points at the left edge), shrinking
            // slightly with depth. The focal card sits at the
            // deck's 1.018x maximum scale, easing to 1.0 a page
            // away on either side.
            CGFloat deckW=self.view.bounds.size.width;
            CGFloat a=fabs(distance);
            CGFloat deckX=distance<0?-(MIN(a,1)*.10+MAX(0,a-1)*.035)*deckW:pageX;
            CGFloat scale=1.018-.018*MIN(a,(CGFloat)1)
                -(distance<0?.008*MIN(MAX(0,a-1),(CGFloat)3):0);
            card.restingTransform=CGAffineTransformMake(scale,0,0,scale,deckX-pageX,0);
        }
        if(card!=self.draggingCard&&card!=self.reboundingCard &&
           !CGAffineTransformEqualToTransform(card.transform,card.restingTransform))
            card.transform=card.restingTransform;
        // Native layering is monotonic in index: older cards stack
        // behind, newer cards in front. The current app has the
        // highest index, so it is topmost at entry; older cards
        // peek from behind on the left, and a newer card overlaps
        // an older focal card's right edge (system behavior).
        CGFloat z=self.gridPresentation?2+card.index:100+card.index*10;
        if(card.layer.zPosition!=z)card.layer.zPosition=z;
        if(card.placement && card.placement.view.layer.zPosition!=z)
            card.placement.view.layer.zPosition=z;
        if(card.staticPoster && card.staticPoster.layer.zPosition!=z)
            card.staticPoster.layer.zPosition=z;
        if(card.alpha!=1)card.alpha=1;
    }
    CGFloat leftEdge=self.pages.contentOffset.x,rightEdge=leftEdge+self.pages.bounds.size.width;
    // Cache transformed frames once: card.frame recomputes from
    // center/bounds/transform on every access, and the title pass
    // below reads every other card's frame for each card.
    NSUInteger cardCount=self.cards.count;
    // Stack buffer, filled only for the scroll window: malloc/free
    // plus a transformed-frame read for every card (including the
    // culled far cards) on every scroll frame was avoidable
    // main-thread work in the swipe path.
    CGRect *frames=alloca(sizeof(CGRect)*MAX(1,cardCount));
    for(NSUInteger i=0;i<cardCount;i++) {
        LCOrbitTaskCard *card=self.cards[i];
        frames[i]=(scrolling&&![self cardInScrollWindow:card pagePosition:pagePosition])?CGRectZero:card.frame;
    }
    for(LCOrbitTaskCard *card in self.cards) {
        if(scrolling&&![self cardInScrollWindow:card pagePosition:pagePosition])continue;
        CGRect cardFrame=frames[card.index];
        CGFloat left=MAX(leftEdge+12,CGRectGetMinX(cardFrame));
        CGFloat right=MIN(rightEdge-12,CGRectGetMaxX(cardFrame));
        if(!self.gridPresentation) {
            // Layering is monotonic in index, so only newer cards
            // can clip this title; scanning the older half too
            // doubled the per-frame title pass for nothing.
            for(NSUInteger oi=card.index+1;oi<cardCount;oi++) {
                LCOrbitTaskCard *other=self.cards[oi];
                if(scrolling&&![self cardInScrollWindow:other pagePosition:pagePosition])continue;
                CGRect otherFrame=frames[other.index];
                // A card whose x-range cannot overlap this one can
                // never move the clip bounds; skipping it keeps the
                // per-frame title pass off the O(n^2) path.
                if(CGRectGetMaxX(otherFrame)<CGRectGetMinX(cardFrame)-5||
                   CGRectGetMinX(otherFrame)>CGRectGetMaxX(cardFrame)+5)continue;
                if(CGRectGetMidX(otherFrame)<CGRectGetMidX(cardFrame))
                    left=MAX(left,CGRectGetMaxX(otherFrame)+5);
                else
                    right=MIN(right,CGRectGetMinX(otherFrame)-5);
            }
        }
        // Native title row is fixed inside its own card (icon inset
        // ~28pt from the card's left edge); it is clipped by whichever
        // card overlaps it, never relocated into the visible strip.
        // Relocating it floated neighbor icons at the screen edge.
        CGFloat iconLeft=CGRectGetMinX(cardFrame)+28*card.transform.a;
        CGFloat iconVisible=MIN(right,iconLeft+28*card.transform.a)-MAX(left,iconLeft);
        TaskSetAlpha(card.icon,MAX(0,MIN(1,iconVisible/(18*card.transform.a))));
        // Constant frame, set at layout/settled time; re-writing it
        // for every card on every scroll frame is wasted work.
        if(!scrolling)TaskSetFrame(card.icon,CGRectMake(28,0,28,28));
        CGFloat nameLeft=CGRectGetMinX(cardFrame)+64*card.transform.a;
        // Reserve the title row's right span for the circular lock
        // badge (shifted a little toward the icon from the edge)
        // so a long app name is never covered by it.
        CGFloat nameRight=card.locked?right-56*card.transform.a:right;
        CGFloat titleWidth=MAX(0,(nameRight-nameLeft)/card.transform.a);
        // Resizing the name label re-lays-out its text; doing that
        // for every card on every scroll frame is main-thread work
        // the finger can feel. Freeze the width while swiping (the
        // alpha below still tracks visibility) and size it exactly
        // on the settled update.
        if(!scrolling)TaskSetFrame(card.name,CGRectMake(64,2,titleWidth,25));
        CGFloat titleVisibility=self.gridPresentation?(titleWidth>=26):MAX(0,MIN(1,(titleWidth-30)/20));
        TaskSetAlpha(card.name,titleVisibility*card.icon.alpha);
        TaskSetAlpha(card.lockBadge,0);
        TaskSetHidden(card.lockBadge,YES);
    }
    // Shared focal lock: shown only when the focal card is locked, as a
    // circular badge in the title row, shifted a little toward the
    // icon from the right edge (not all the way to the icon), fading
    // as the deck moves away from the focal page so two locks never
    // appear.
    if(self.focalLockBadge) {
        NSInteger focalIndex=(NSInteger)llround(pagePosition);
        focalIndex=MAX(0,MIN((NSInteger)self.cards.count-1,focalIndex));
        LCOrbitTaskCard *focal=self.cards[focalIndex];
        CGFloat lockAlpha=0;
        if(focal.locked&&!focal.hidden)
            lockAlpha=self.gridPresentation?1:MAX(0,MIN(1,1-fabs(pagePosition-(CGFloat)focalIndex)*2));
        TaskSetAlpha(self.focalLockBadge,lockAlpha);
        TaskSetHidden(self.focalLockBadge,lockAlpha<=0.01);
        if(lockAlpha>0.01) {
            // Level with the app label row, a 24pt circle shifted
            // 28pt toward the icon from the right edge, inside the
            // card (not hanging on/outside the edge). Cap it at
            // the focal card's visible right edge: when a newer
            // card overlaps an older focal card, the badge (frontmost
            // in the overlay) must stay on the focal card's visible
            // strip instead of appearing on the newer card.
            CGFloat visibleRight=focal.bounds.size.width;
            CGFloat focalScale=MAX(.01,focal.transform.a);
            visibleRight=MIN(visibleRight,(rightEdge-12-CGRectGetMinX(frames[focal.index]))/focalScale);
            if(!self.gridPresentation) {
                for(NSUInteger oi=focal.index+1;oi<cardCount;oi++) {
                    LCOrbitTaskCard *other=self.cards[oi];
                    if(scrolling&&![self cardInScrollWindow:other pagePosition:pagePosition])continue;
                    if(CGRectGetMidX(frames[other.index])<=CGRectGetMidX(frames[focal.index]))continue;
                    visibleRight=MIN(visibleRight,(CGRectGetMinX(frames[other.index])-5-CGRectGetMinX(frames[focal.index]))/focalScale);
                }
            }
            CGRect badgeRect=CGRectMake(MAX(0,visibleRight-52),2,24,24);
            TaskSetFrame(self.focalLockBadge,[focal convertRect:badgeRect toView:self.view]);
            // Reordering the hierarchy every scroll frame is waste;
            // only re-front when something else actually covered it.
            UIView *front=self.view.subviews.lastObject;
            if(front!=self.focalLockBadge&&front!=self.killAllButton) {
                [self.view bringSubviewToFront:self.focalLockBadge];
                if(self.killAllButton)[self.view bringSubviewToFront:self.killAllButton];
            }
        }
    }
}
- (void)selectPage:(NSUInteger)page {
    if(self.selectedIndex/self.cardsPerPage!=page)
        self.selectedIndex=MIN(self.cards.count-1,page*self.cardsPerPage);
}
- (void)scrollViewDidScroll:(UIScrollView *)scrollView {
    if(scrollView!=self.pages)return;
    if(self.stride>0&&self.cards.count) {
        NSUInteger lastPage=(self.cards.count-1)/self.cardsPerPage;
        [self selectPage:MIN(lastPage,(NSUInteger)MAX(0,llround(scrollView.contentOffset.x/self.stride)))];
    }
    // UIKit scroll delegates run every frame. Disable Core Animation's
    // implicit actions for the geometry updates, without disabling the
    // explicit spring animations used by entry, exit, and task selection.
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [self updateDeck];
    [self updateLiveGeometry];
    [CATransaction commit];
}
- (void)scrollViewWillBeginDragging:(UIScrollView *)scrollView {
    if(scrollView!=self.pages)return;
    [self finishEntrance];
    // Grabbing mid-glide catches the deck exactly where it is:
    // the frame-driven offset is already the real offset.
    [self stopDeckGlide];
    self.pendingReturnVelocity=0;self.hasPendingGlide=NO;
    scrollView.decelerationRate=UIScrollViewDecelerationRateNormal;
    self.scrollingDeck=YES;
}
- (void)scrollViewWillEndDragging:(UIScrollView *)scrollView withVelocity:(CGPoint)velocity targetContentOffset:(inout CGPoint *)offset {
    if(scrollView!=self.pages||!self.stride||!self.cards.count)return;
    CGFloat current=scrollView.contentOffset.x/self.stride;
    CGFloat lastPage=(self.cards.count-1)/self.cardsPerPage;
    // Native momentum: a fling glides across several cards and
    // snaps to the card nearest the projected resting point. The
    // old start+-1 clamp killed every swipe after one card, which
    // read as stutter next to the system switcher's long glide.
    // velocity is pt/ms; ~320ms of travel is the projection
    // (220ms still stopped a hard fling after ~2 cards).
    CGFloat projected=(scrollView.contentOffset.x+velocity.x*320)/self.stride;
    CGFloat page=fabs(velocity.x)>.05?round(projected):round(current);
    // Pulling back toward the current app (leftward flick, offset
    // velocity positive) with any real force goes straight to the
    // top/current card, the way the system switcher returns: a
    // deliberate return flick must not strand the user several
    // cards short, swiping again and again. A medium flick whose
    // projection lands within a page of either end also snaps to
    // that end instead of stopping one card short of it.
    // .9pt/ms was too high a bar: an ordinary return flick
    // (550-900pt/s) never qualified and stranded short of the
    // top card. Any deliberate flick back toward the current
    // app goes straight to the top card, like the system
    // switcher; a medium flick projecting near the end too.
    BOOL returnToTop=velocity.x>=.55&&current<lastPage-.5;
    if(returnToTop)page=lastPage;
    else if(velocity.x>.35&&projected>=lastPage-1)page=lastPage;
    else if(velocity.x<-.35&&projected<=1)page=0;
    page=MIN(MAX(0,page),lastPage);
    scrollView.decelerationRate=UIScrollViewDecelerationRateNormal;
    // Only the return to the top card gets the fast driven
    // glide. Ordinary left/right swipes keep the native
    // UIScrollView momentum/deceleration untouched -- routing
    // every release through a spring made normal swipes feel
    // instant and animationless. Deceleration writes the real
    // offset each frame, so titles stay glued to their cards.
    CGFloat target=page*self.stride;
    BOOL topGlide=(page>=lastPage&&velocity.x>.35&&current<lastPage-.5);
    if(topGlide&&fabs(target-scrollView.contentOffset.x)>=.5&&
       !UIAccessibilityIsReduceMotionEnabled()) {
        self.pendingReturnVelocity=velocity.x;
        self.pendingGlideTarget=target;
        self.hasPendingGlide=YES;
        offset->x=scrollView.contentOffset.x;offset->y=0;
        return;
    }
    offset->x=target;offset->y=0;
}
- (void)startDeckGlide {
    CGFloat velocity=self.pendingReturnVelocity;self.pendingReturnVelocity=0;
    CGFloat target=self.pendingGlideTarget;self.hasPendingGlide=NO;
    if(!self.stride||!self.cards.count||self.restoring||self.transitioning)return;
    CGFloat distance=target-self.pages.contentOffset.x;
    if(fabs(distance)<.5){[self deckScrollSettled];return;}
    // Drive the glide frame by frame instead of animating
    // contentOffset with a property animator. An animator sets
    // the MODEL offset to the target immediately while the
    // presentation layer travels: updateDeck/updateLiveGeometry
    // read the model offset, so card transforms and the live
    // surfaces jumped to the destination at once while the
    // title icons/names (riding the presentation scroll) were
    // still flying behind -- card arrived, icon trailing.
    // Writing the real offset every display frame keeps model
    // and presentation identical, so card, poster/live surface
    // and title row move as one piece, like the native deck.
    [self stopDeckGlide];
    [self.pages setContentOffset:self.pages.contentOffset animated:NO];
    self.scrollingDeck=YES;
    self.glideTarget=target;
    // Finger velocity (pt/ms -> pt/s), moderated so a hard
    // flick does not teleport but still leaves at speed; the
    // signed value also handles snap-back (release against the
    // target keeps moving with the finger briefly, then the
    // spring pulls it back, like the system).
    self.glideVelocity=MAX(-3400,MIN(3400,velocity*1000));
    self.glideLastTime=0;
    self.glideLink=[CADisplayLink displayLinkWithTarget:self selector:@selector(deckGlideStep:)];
    if(@available(iOS 15.0,*))
        self.glideLink.preferredFrameRateRange=CAFrameRateRangeMake(80,120,120);
    [self.glideLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)stopDeckGlide {
    [self.glideLink invalidate];self.glideLink=nil;
}
- (void)deckGlideStep:(CADisplayLink *)link {
    if(link!=self.glideLink)return;
    if(self.restoring||self.transitioning||!self.stride||!self.cards.count) {
        [self stopDeckGlide];return;
    }
    CFTimeInterval dt=self.glideLastTime>0?link.timestamp-self.glideLastTime:1.0/120;
    self.glideLastTime=link.timestamp;
    dt=MAX(1.0/240,MIN(dt,1.0/30));
    CGFloat offset=self.pages.contentOffset.x;
    CGFloat distance=self.glideTarget-offset;
    if(fabs(distance)<.5&&fabs(self.glideVelocity)<60) {
        [self stopDeckGlide];
        if(fabs(distance)>=.01)
            [self.pages setContentOffset:CGPointMake(self.glideTarget,0) animated:NO];
        [self deckScrollSettled];
        return;
    }
    // Spring toward the top card, integrated in substeps so it
    // stays stable at any refresh rate: omega ~15 rad/s gets
    // there fast (well under half a second) with the travel
    // still visible, damping .96 arrives without bounce.
    CGFloat omega=15,damping=.96;
    NSInteger steps=MAX(1,(NSInteger)ceil(dt/(1.0/240)));
    CGFloat h=dt/steps;
    for(NSInteger i=0;i<steps;i++) {
        CGFloat accel=omega*omega*(self.glideTarget-offset)
                     -2*damping*omega*self.glideVelocity;
        self.glideVelocity+=accel*h;
        offset+=self.glideVelocity*h;
    }
    // Setting the offset fires scrollViewDidScroll, which
    // re-places transforms, live surfaces and title alphas
    // from this exact offset in the same frame.
    [self.pages setContentOffset:CGPointMake(offset,0) animated:NO];
}
- (void)scrollViewDidEndDragging:(UIScrollView *)scrollView willDecelerate:(BOOL)decelerate {
    if(scrollView!=self.pages)return;
    if(self.hasPendingGlide){[self startDeckGlide];return;}
    if(decelerate)return;
    if(self.stride&&self.cards.count) {
        CGFloat target=(self.selectedIndex/self.cardsPerPage)*self.stride;
        if(fabs(scrollView.contentOffset.x-target)>=.5) {
            if(UIAccessibilityIsReduceMotionEnabled()) {
                [scrollView setContentOffset:CGPointMake(target,0) animated:NO];
            } else {
                // Same frame-driven glide: an animated
                // setContentOffset separates model from
                // presentation and the title icons trail.
                self.pendingReturnVelocity=0;
                self.pendingGlideTarget=target;
                self.hasPendingGlide=YES;
                [self startDeckGlide];
                return;
            }
        }
    }
    [self deckScrollSettled];
}
- (void)deckScrollSettled {
    self.scrollingDeck=NO;
    self.pages.decelerationRate=UIScrollViewDecelerationRateNormal;
    [CATransaction begin];[CATransaction setDisableActions:YES];
    [self updateDeck];[self updateLiveGeometry];
    [CATransaction commit];
    [self scheduleScrollPosterCapture];
}
- (void)scrollViewDidEndDecelerating:(UIScrollView *)scrollView { if(scrollView==self.pages)[self deckScrollSettled]; }
- (void)scrollViewDidEndScrollingAnimation:(UIScrollView *)scrollView { if(scrollView==self.pages)[self deckScrollSettled]; }
- (BOOL)gestureRecognizerShouldBegin:(UIGestureRecognizer *)gesture {
    if(self.restoring||self.transitioning)return NO;
    // Belt-and-suspenders for the card pan: it may only begin on
    // vertical-dominant displacement. Returning NO fails it, which
    // releases the pages scroll pan waiting on it, so a horizontal
    // swipe can never be swallowed by the card drag.
    if([gesture isKindOfClass:LCOrbitVerticalPanGestureRecognizer.class]) {
        CGPoint translation=[(LCOrbitVerticalPanGestureRecognizer *)gesture translationInView:self.view];
        if(fabs(translation.y)<=fabs(translation.x))return NO;
    }
    return YES;
}
- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gesture shouldReceiveTouch:(UITouch *)touch {
    if(gesture.view==self.view) { if([touch.view isDescendantOfView:self.dock]||touch.view==self.killAllButton)return NO;for(LCOrbitTaskCard *card in self.cards)if([touch.view isDescendantOfView:card])return NO; }
    return YES;
}
- (NSString *)lockIdentityForTask:(NSDictionary *)task { return TaskLockIdentity(task); }
- (NSMutableSet<NSString *> *)lockedTaskIdentities { return TaskLockedIdentities(); }
- (void)saveLockedTaskIdentities { TaskSaveLockedIdentities(); }
- (BOOL)isTaskLocked:(NSDictionary *)task { return TaskIsLocked(task); }
- (void)refreshLockStateForCard:(LCOrbitTaskCard *)card {
    if(!card||card.index>=self.tasks.count)return;
    NSDictionary *task=self.tasks[card.index];
    card.locked=[self isTaskLocked:task];
    UIImageSymbolConfiguration *lockConfiguration=[UIImageSymbolConfiguration configurationWithPointSize:14 weight:UIImageSymbolWeightSemibold];
    card.lockBadge.image=[UIImage systemImageNamed:@"lock.fill" withConfiguration:lockConfiguration];
    card.lockBadge.backgroundColor=UIColor.clearColor;
    card.lockBadge.alpha=0;
    card.lockBadge.hidden=YES;
    NSString *title=task[@"title"]?:@"App";
    card.accessibilityLabel=card.locked?[title stringByAppendingString:@"，已锁定"]:title;
    card.accessibilityHint=@"长按锁定或解锁，锁定后后台保活且一键退出时保留";
    __weak LCOrbitTaskCard *weakCard=card;
    NSString *lockAction=card.locked?@"解锁 App":@"锁定 App";
    card.accessibilityCustomActions=@[
        [[UIAccessibilityCustomAction alloc] initWithName:@"打开 App" actionHandler:^BOOL(UIAccessibilityCustomAction *action){[weakCard.owner activateCard:weakCard];return YES;}],
        [[UIAccessibilityCustomAction alloc] initWithName:lockAction actionHandler:^BOOL(UIAccessibilityCustomAction *action){[weakCard.owner toggleLockForCard:weakCard];return YES;}],
        [[UIAccessibilityCustomAction alloc] initWithName:@"关闭 App" actionHandler:^BOOL(UIAccessibilityCustomAction *action){[weakCard.owner closeCard:weakCard];return YES;}]
    ];
    [card bringSubviewToFront:card.touchShield];
    // The shared focal badge is the only lock ever drawn; refreshing any
    // card just re-evaluates it in updateDeck.
    if(self.stride&&self.cards.count)[self updateDeck];
}
- (void)syncKeepAliveForLockedTasks {
    // A locked card means: keep this app alive in the background and never
    // auto-close it. Drive the original silent-audio keep-alive engine:
    // on (unlimited, watchdog revive) while any running task is locked, off
    // when the last running lock is removed. The lock itself is persisted by
    // guest identity, so reopening the app restores it without setting again.
    // Kill-all already skips locked apps.
    // Reuse the deck's task snapshot first; only scan running tasks
    // when no deck card is locked (a locked task excluded from the
    // deck must still count). No locks at all needs no scan.
    BOOL anyLocked=NO;
    if([self lockedTaskIdentities].count) {
        for(NSDictionary *task in self.tasks)
            if([self isTaskLocked:task]){anyLocked=YES;break;}
        if(!anyLocked)
            for(NSDictionary *task in [LCOrbitMultitask runningTasks])
                if([self isTaskLocked:task]){anyLocked=YES;break;}
    }
    // Write only values that actually change: this runs on every
    // card-page entry, and each setObject rewrites the whole config
    // JSON (+ backup) under a file lock while synchronize reloads
    // it from disk.
    LCOrbitPreferences *preferences=[LCOrbitStorage preferences];
    BOOL changed=NO;
    NSString *enabledKey=[LCOrbitStorage key:@"keepAliveEnabled" forModule:@"LCFloatingMenu"];
    id storedEnabled=[preferences objectForKey:enabledKey];
    if(!storedEnabled || [storedEnabled boolValue]!=anyLocked) {
        [preferences setObject:@(anyLocked) forKey:enabledKey];changed=YES;
    }
    if(anyLocked) {
        NSString *minutesKey=[LCOrbitStorage key:@"keepAliveMinutes" forModule:@"LCFloatingMenu"];
        if(![[preferences objectForKey:minutesKey] isEqual:@0]) {
            [preferences setObject:@0 forKey:minutesKey];changed=YES;
        }
        NSString *watchdogKey=[LCOrbitStorage key:@"keepAliveWatchdog" forModule:@"LCFloatingMenu"];
        if(![[preferences objectForKey:watchdogKey] boolValue]) {
            [preferences setObject:@YES forKey:watchdogKey];changed=YES;
        }
        [[LCOrbitKeepAlive shared] installObservers];
    }
    if(changed) [preferences synchronize];
    [[LCOrbitKeepAlive shared] refreshConfiguration];
}
- (void)setLocked:(BOOL)locked forCard:(LCOrbitTaskCard *)card {
    if(!card||card.index>=self.tasks.count)return;
    if(!TaskLockIdentity(self.tasks[card.index]))return;
    TaskSetLocked(locked,self.tasks[card.index]);
    [self syncKeepAliveForLockedTasks];
    for(LCOrbitTaskCard *other in self.cards)
        [self refreshLockStateForCard:other];
    [self updateDeck];[self updateLiveGeometry];
}
- (void)toggleLockForCard:(LCOrbitTaskCard *)card {
    [self setLocked:!card.locked forCard:card];
}
- (void)cardLongPressed:(UILongPressGestureRecognizer *)longPress {
    LCOrbitTaskCard *card=(id)longPress.view;
    if(![card isKindOfClass:LCOrbitTaskCard.class]||self.restoring||self.transitioning)return;
    if(longPress.state==UIGestureRecognizerStateBegan) {
        card.lockGestureActive=YES;
        [self toggleLockForCard:card];
        UIImpactFeedbackGenerator *feedback=[[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
        [feedback prepare];
        [feedback impactOccurred];
    } else if(longPress.state==UIGestureRecognizerStateEnded||
              longPress.state==UIGestureRecognizerStateCancelled||
              longPress.state==UIGestureRecognizerStateFailed) {
        card.lockGestureActive=NO;
    }
}
- (void)cardTapped:(UITapGestureRecognizer *)tap {if(tap.state==UIGestureRecognizerStateEnded)[self activateCard:(id)tap.view]; }
- (void)pressDown:(UIButton *)sender {
    [UIView animateWithDuration:.12 delay:0 usingSpringWithDamping:1.0 initialSpringVelocity:0
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{sender.transform=CGAffineTransformMakeScale(.96,.96);} completion:nil];
}
- (void)pressUp:(UIButton *)sender {
    [UIView animateWithDuration:.22 delay:0 usingSpringWithDamping:.85 initialSpringVelocity:.4
        options:UIViewAnimationOptionBeginFromCurrentState|UIViewAnimationOptionAllowUserInteraction
        animations:^{sender.transform=CGAffineTransformIdentity;} completion:nil];
}
- (void)killAllTapped:(UIButton *)sender {
    if(self.restoring||!sender.enabled)return;
    sender.enabled=NO;
    // First tap must work: close BEFORE dismissing, using the deck's
    // own validated task snapshot merged with any running task not
    // in the deck. Dismissing first restored placements and could
    // re-record windows, so token matching in closeTask failed and
    // only the second kill-all (fresh deck, fresh tokens) exited.
    // Lock state is re-read fresh per task, so an app just unlocked
    // in this deck is closed on this same tap; keep-alive is synced
    // first so an unlocked resident app is not revived.
    LCOrbitTaskOverviewController *strongSelf=self;
    [strongSelf syncKeepAliveForLockedTasks];
    NSMutableArray<NSDictionary *> *tasks=[NSMutableArray array];
    NSMutableSet<NSString *> *seen=[NSMutableSet set];
    for(NSDictionary *task in strongSelf.tasks) {
        NSString *token=task[@"token"];
        if(token)[seen addObject:token];
        [tasks addObject:task];
    }
    for(NSDictionary *task in [LCOrbitMultitask runningTasks]) {
        NSString *token=task[@"token"];
        if(token&&[seen containsObject:token])continue;
        if(token)[seen addObject:token];
        [tasks addObject:task];
    }
    for(NSDictionary *task in tasks) {
        if([strongSelf isTaskLocked:task])continue;
        NSError *error=nil;
        if([task[@"native"] boolValue])
            [LCOrbitMultitask closeTask:task error:&error];
        else
            [LCOrbitMultitask closeTaskFromOverview:task error:&error];
    }
    [strongSelf syncKeepAliveForLockedTasks];
    [LCOrbitTaskSwitcher dismiss];
    [LCOrbitMultitask showHome];
}
- (void)backgroundTapped:(UITapGestureRecognizer *)tap {if(tap.state==UIGestureRecognizerStateEnded)[LCOrbitTaskSwitcher dismissAnimatedWithHome]; }
- (void)setDockVisible:(BOOL)visible {
    self.dock.transform=visible?CGAffineTransformIdentity:CGAffineTransformMakeTranslation(0,32);
    self.dockGlass.effect=visible?[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThinMaterialDark]:nil;
    self.dockScroll.alpha=visible?1:0;
    // Empty label alpha is driven by entrance/dismiss animations, not Dock.
}
- (void)alignPreviewOfCard:(LCOrbitTaskCard *)card toFrame:(CGRect)frame {
    if(CGRectIsEmpty(frame)||CGRectIsEmpty(card.preview.bounds))return;
    CGRect target=[self.pages convertRect:frame fromView:self.view];
    CGFloat sx=target.size.width/card.preview.bounds.size.width;
    CGFloat sy=target.size.height/card.preview.bounds.size.height;
    CGFloat x=CGRectGetMidX(target)-card.center.x;
    CGFloat y=CGRectGetMidY(target)-card.center.y-sy*(CGRectGetMidY(card.preview.frame)-CGRectGetMidY(card.bounds));
    card.transform=CGAffineTransformMake(sx,0,0,sy,x,y);
}
- (CGRect)expandedFrameForCard:(LCOrbitTaskCard *)card {
    LCOrbitTaskPlacement *placement=card.placement;
    return placement?[self.view convertRect:placement.originalFrame fromView:placement.parent]:self.view.bounds;
}
- (void)runTransitionWithDuration:(NSTimeInterval)duration damping:(CGFloat)damping velocity:(CGFloat)velocity
                      animations:(void (^)(void))animations completion:(void (^)(void))completion {
    if(self.transitionAnimator.state==UIViewAnimatingStateActive) {
        // Never overwrite a live animator: its completion would be
        // lost and transitioning/pages.scrollEnabled left stuck.
        UIViewPropertyAnimator *previous=self.transitionAnimator;
        [previous stopAnimation:NO];
        [previous finishAnimationAtPosition:UIViewAnimatingPositionEnd];
        if(self.restoring||CurrentOverview!=self||self.transitioning)return;
    }
    self.transitioning=YES;
    self.pages.scrollEnabled=NO;
    if(UIAccessibilityIsReduceMotionEnabled()){
        // Clear the flag before completing: leaving it set made every
        // later animateDismiss return early, trapping the user on
        // the card page with no way back to the host.
        self.transitioning=NO;self.pages.scrollEnabled=YES;completion();return;
    }
    UISpringTimingParameters *timing=[[UISpringTimingParameters alloc] initWithDampingRatio:damping
                                                                         initialVelocity:CGVectorMake(0,velocity)];
    UIViewPropertyAnimator *animator=[[UIViewPropertyAnimator alloc] initWithDuration:duration timingParameters:timing];
    self.transitionAnimator=animator;
    [animator addAnimations:animations];
    __weak typeof(self) weakSelf=self;
    __weak UIViewPropertyAnimator *weakAnimator=animator;
    [animator addCompletion:^(UIViewAnimatingPosition position){
        LCOrbitTaskOverviewController *owner=weakSelf;
        if(!owner)return;
        if(owner.transitionAnimator==weakAnimator)owner.transitionAnimator=nil;
        owner.transitioning=NO;
        owner.pages.scrollEnabled=YES;
        [owner.view setNeedsLayout];
        // Run completion even when interrupted (background/rotation
        // stop): dropping it left dismiss-with-home unfinished and
        // the grey deck on screen. Guard only against a deck that
        // was already replaced/restored by another path.
        if(CurrentOverview==owner&&!owner.restoring)completion();
    }];
    [animator startAnimation];
}
- (void)closeCard:(LCOrbitTaskCard *)card velocity:(CGFloat)velocity closeInPlace:(BOOL)closeInPlace {
    if(!card||self.restoring||self.transitioning||card.index>=self.tasks.count)return;
    [self finishEntrance];
    [self stopRebound];
    NSUInteger index=card.index;
    CGRect frame=[card.preview convertRect:card.preview.bounds toView:self.view];
    CGFloat travel=MAX(30,CGRectGetMaxY(frame)+60);
    CGFloat speed=MAX(0,MIN(5,-velocity/travel));
    NSTimeInterval flyDuration=velocity< -1?MAX(.14,MIN(.28,travel/MAX(1,-velocity))):.28;
    __weak typeof(self) weakSelf=self;
    [self runTransitionWithDuration:flyDuration damping:.92 velocity:speed animations:^{
        card.transform=CGAffineTransformConcat(card.transform,CGAffineTransformMakeTranslation(0,-travel));
        card.alpha=0;
        weakSelf.focalLockBadge.alpha=0;
        card.placement.view.alpha=0;
        [weakSelf updateLiveGeometry];
    } completion:^{[weakSelf performTaskAtIndex:index close:YES];}];
}
- (void)expandCard:(LCOrbitTaskCard *)card completion:(void (^)(void))completion {
    [self finishEntrance];
    [self stopRebound];
    [self runTransitionWithDuration:.24 damping:.88 velocity:0 animations:^{
        // Backdrop stays opaque through expand: fading it revealed
        // the previous guest live fullscreen around the expanding
        // poster (switch flicker). Native keeps the switcher
        // backdrop until the selected app is fullscreen.
        [self setBackdropAlpha:1];
        self.killAllButton.alpha=0;
        self.emptyLabel.alpha=0;
        [self setDockVisible:NO];
        for(LCOrbitTaskCard *other in self.cards) {
            other.icon.alpha=0;
            other.name.alpha=0;
            other.lockBadge.alpha=0;
            self.focalLockBadge.alpha=0;
            if(other==card)continue;
            other.alpha=0;
            other.placement.view.alpha=0;
        }
        card.alpha=1;
        card.preview.alpha=1;card.centerIcon.alpha=0;card.centerIcon.hidden=YES;if(card.hasCachedPoster){card.cachedPosterView.hidden=NO;card.scrollPoster.hidden=!card.scrollPosterReady;if(card.placement)card.placement.view.hidden=YES;}else if(card.placement){card.placement.view.hidden=NO;card.placement.view.alpha=1;}
        // Poster/preview corners square off as the card expands
        // to full screen; keeping 36pt until activation then
        // jumping to the guest's square frame read as a flash.
        card.preview.layer.cornerRadius=0;
        if(card.cachedPosterView)card.cachedPosterView.layer.cornerRadius=0;
        if(card.scrollPoster)card.scrollPoster.layer.cornerRadius=0;
        [self alignPreviewOfCard:card toFrame:[self expandedFrameForCard:card]];
        [self updateLiveGeometry];
        // Icon-only posters live in the host layer and must expand with the
        // card instead of remaining a rounded tile during task activation.
        if(card.staticPoster)card.staticPoster.layer.cornerRadius=0;
        if(card.placement)card.placement.view.layer.cornerRadius=card.placement.cornerRadius;
    } completion:completion];
}
- (void)dockAppTapped:(LCOrbitTaskDockButton *)button {
    if(self.restoring||self.transitioning||button.tag<0||(NSUInteger)button.tag>=self.apps.count)return;
    NSDictionary *app=self.apps[button.tag];
    void(^handler)(NSDictionary *)=self.launchHandler;
    void (^complete)(void)=^{
        [LCOrbitTaskSwitcher dismiss];
        if(handler)handler(app);
    };
    [self finishEntrance];
    [self stopRebound];
    [button layoutIfNeeded];
    CGRect sourceFrame=[button.artwork convertRect:button.artwork.bounds toView:self.view];
    for(LCOrbitTaskCard *card in self.cards) {
        NSDictionary *task=self.tasks[card.index];
        if(SameGuest(app,task)) {
            CGRect preview=[card.preview convertRect:card.preview.bounds toView:self.view];
            if(!CGRectIntersectsRect(preview,self.view.bounds)){
                [self alignPreviewOfCard:card toFrame:sourceFrame];
                [self updateLiveGeometry];
            }
            [self expandCard:card completion:complete];
            return;
        }
    }
    BOOL needsCover=handler&&[app[@"launchable"] boolValue]&&![app[@"builtin"] boolValue]&&![app[@"classicOnly"] boolValue];
    if(UIAccessibilityIsReduceMotionEnabled()&&!needsCover){complete();return;}
    UIView *surface=[[UIView alloc] initWithFrame:sourceFrame];
    surface.accessibilityIdentifier=@"orbit.dock.launch";
    surface.userInteractionEnabled=NO;
    surface.backgroundColor=[UIColor colorWithWhite:.13 alpha:1];
    surface.layer.cornerCurve=kCACornerCurveContinuous;
    surface.layer.cornerRadius=self.dockIconSize*.225;
    surface.clipsToBounds=YES;
    UIView *icon=[self dockArtworkForApp:app size:self.dockIconSize current:NO];
    [surface addSubview:icon];
    [self.view addSubview:surface];
    [self runTransitionWithDuration:.30 damping:.90 velocity:0 animations:^{
        [self setBackdropAlpha:1]; // opaque through expand, see expandCard
        self.killAllButton.alpha=0;
        self.emptyLabel.alpha=0;
        self.pages.alpha=0;
        for(LCOrbitTaskPlacement *placement in self.placements) {
            placement.view.alpha=0;
            placement.shadow.alpha=0;
        }
        // The icon-only cards live outside the overview's pages/window.
        // Hide those host-layer posters alongside the live task views.
        for(LCOrbitTaskCard *card in self.cards){card.alpha=0;if(card.staticPoster)card.staticPoster.alpha=0;}
        [self setDockVisible:NO];
        surface.frame=self.view.bounds;
        surface.layer.cornerRadius=0;
        icon.center=CGPointMake(CGRectGetMidX(surface.bounds),CGRectGetMidY(surface.bounds));
        icon.transform=CGAffineTransformMakeScale(1.3,1.3);
    } completion:^{
        if(needsCover)KeepDockLaunchCover(self.hostScene,app,surface,icon);
        complete();
    }];
}
- (BOOL)accessibilityPerformEscape { [LCOrbitTaskSwitcher dismiss];return YES; }
- (void)stopRebound {
    if(!self.reboundAnimator){self.reboundingCard=nil;return;}
    [self.reboundAnimator stopAnimation:YES];
    self.reboundAnimator=nil;
    LCOrbitTaskCard *card=self.reboundingCard;
    self.reboundingCard=nil;
    card.transform=card.restingTransform;card.alpha=1;
    [self updateLiveGeometry];
}
- (void)cardPanned:(LCOrbitVerticalPanGestureRecognizer *)pan {
    LCOrbitTaskCard *card=(id)pan.view;
    if(![card isKindOfClass:LCOrbitTaskCard.class]||self.restoring||self.transitioning)return;
    CGPoint translation=[pan translationInView:self.view],velocity=[pan velocityInView:self.view];
    if(pan.state==UIGestureRecognizerStateBegan) {
        if(card.lockGestureActive)return;
        // Direction was already arbitrated by the recognizer subclass
        // on displacement; a second velocity gate here could reject
        // a legit vertical drag whose first velocity sample is noisy.
        [self finishEntrance];
        CALayer *visible=self.reboundingCard==card?card.layer.presentationLayer:nil;
        CGFloat offset=visible?visible.affineTransform.ty-card.restingTransform.ty:0;
        [self stopRebound];
        self.draggingCard=card;
        self.dragStartOffset=offset;
        [self updateDeck];
    }
    if(self.draggingCard!=card)return;
    if(pan.state==UIGestureRecognizerStateBegan||pan.state==UIGestureRecognizerStateChanged||pan.state==UIGestureRecognizerStateEnded) {
        CGFloat y=translation.y+self.dragStartOffset;
        if(y>0)y=.5*y/(1+y/MAX(1,card.preview.bounds.size.height)); // downward rubber band
        card.transform=CGAffineTransformConcat(card.restingTransform,CGAffineTransformMakeTranslation(0,y));
        [self updateLiveGeometry];
    }
    if(pan.state!=UIGestureRecognizerStateEnded&&pan.state!=UIGestureRecognizerStateCancelled&&pan.state!=UIGestureRecognizerStateFailed)return;
    self.draggingCard=nil;
    CGFloat projected=translation.y+self.dragStartOffset+.12*MAX(-2200,MIN(1400,velocity.y));
    BOOL upward=translation.y< -8&&fabs(translation.y)>fabs(translation.x)*1.12;
    if(pan.state==UIGestureRecognizerStateEnded&&upward&&projected< -card.preview.bounds.size.height*.23) {
        [self closeCard:card velocity:velocity.y];
        return;
    }

    CGFloat offset=card.transform.ty-card.restingTransform.ty;
    if(UIAccessibilityIsReduceMotionEnabled()||fabs(offset)<.5) {
        card.transform=card.restingTransform;card.alpha=1;
        [self updateDeck];[self updateLiveGeometry];
        return;
    }
    CGFloat springVelocity=pan.state==UIGestureRecognizerStateEnded?MAX(-4,MIN(4,velocity.y/-offset)):0;
    UISpringTimingParameters *timing=[[UISpringTimingParameters alloc] initWithDampingRatio:.84
                                                                         initialVelocity:CGVectorMake(0,springVelocity)];
    self.reboundingCard=card;
    UIViewPropertyAnimator *animator=[[UIViewPropertyAnimator alloc] initWithDuration:.32 timingParameters:timing];
    self.reboundAnimator=animator;
    __weak typeof(self) weakSelf=self;
    [animator addAnimations:^{ card.transform=card.restingTransform;card.alpha=1;[weakSelf updateLiveGeometry]; }];
    __weak UIViewPropertyAnimator *weakAnimator=animator;
    [animator addCompletion:^(UIViewAnimatingPosition position){
        LCOrbitTaskOverviewController *owner=weakSelf;
        if(!owner||owner.reboundAnimator!=weakAnimator)return;
        owner.reboundAnimator=nil;owner.reboundingCard=nil;
        [owner updateDeck];[owner updateLiveGeometry];
        [owner.view setNeedsLayout];
    }];
    [animator startAnimation];
}
- (void)activateCard:(LCOrbitTaskCard *)card {
    if(!card||self.restoring||self.transitioning||card.index>=self.tasks.count)return;
    NSUInteger index=card.index;
    // No tap-time prewarm: resume only after performTask activates
    // the scene to foreground, same order as host entry.
    __weak typeof(self) weakSelf=self;
    [self expandCard:card completion:^{[weakSelf performTaskAtIndex:index close:NO];}];
}
- (void)closeCard:(LCOrbitTaskCard *)card { [self closeCard:card velocity:0]; }
- (void)closeCard:(LCOrbitTaskCard *)card velocity:(CGFloat)velocity {
    [self closeCard:card velocity:velocity closeInPlace:YES];
}
- (void)performTaskAtIndex:(NSUInteger)index close:(BOOL)close {
    if(index>=self.tasks.count||index>=self.cards.count){
        // Task list changed mid-transition: restore chrome/card
        // alpha faded by expand/close instead of leaving a grey deck.
        self.transitioning=NO;self.pages.scrollEnabled=YES;
        [self setBackdropAlpha:1];self.killAllButton.alpha=1;self.emptyLabel.alpha=1;self.pages.alpha=1;
        for(LCOrbitTaskCard *card in self.cards){card.alpha=1;card.preview.alpha=1;card.placement.view.alpha=1;}
        [self updateDeck];[self updateLiveGeometry];
        return;
    }
    NSDictionary *task=self.tasks[index];
    UIWindowScene *scene=self.hostScene;
    NSError *error=nil;
    if(close) {
        LCOrbitTaskCard *card=self.cards[index];
        LCOrbitTaskPlacement *placement=card.placement;
        NSMutableDictionary *frames=[NSMutableDictionary dictionary];
        for(LCOrbitTaskCard *other in self.cards) if(other!=card&&other.index<self.tasks.count) {
            NSString *token=self.tasks[other.index][@"token"];
            if(token) frames[token]=[NSValue valueWithCGRect:
                [other.preview convertRect:other.preview.bounds toView:self.view]];
        }

        // Exit callbacks can run synchronously. Release only this preview
        // before closing so a callback cannot dismiss the surviving deck.
        if(placement) [self.placements removeObjectIdenticalTo:placement];
        BOOL success=[LCOrbitMultitask closeTaskFromOverview:task error:&error];
        self.transitioning=NO;
        self.pages.scrollEnabled=YES;
        if(success) {
            if(placement) {
                placement.hidden=YES;
                [placement restore];
                [placement restoreConstraints];
            }
            [self removeClosedTaskWithToken:task[@"token"]];
            if(!self.cards.count && !self.apps.count) {
                [LCOrbitTaskSwitcher dismissAnimatedWithHome];
                return;
            }
            if(!UIAccessibilityIsReduceMotionEnabled()) [self animateReflowFromFrames:frames];
            return;
        }
        if(placement) [self.placements addObject:placement];
        card.alpha=1;
        placement.view.alpha=1;
        [self updateDeck];
        [self updateLiveGeometry];
        NSString *message=error.localizedDescription?:@"此任务已结束或发生变化。";
        UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification,message);
        UIViewController *presenter=CurrentOverview?:scene.keyWindow.rootViewController;
        UIAlertController *alert=[UIAlertController alertControllerWithTitle:@"无法操作此 App" message:message preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"好" style:UIAlertActionStyleDefault handler:nil]];
        [presenter presentViewController:alert animated:NO completion:nil];
        return;
    } else {
        BOOL success=[LCOrbitMultitask activateTask:task error:&error];
        if(success)return;
        [LCOrbitTaskSwitcher dismiss];
        // Fall through to the announcement + alert below;
        // this branch used to build an alert it never presented
        // and announce the failure twice.
    }
    NSString *message=error.localizedDescription?:@"此任务已结束或发生变化。";
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification,message);
    UIViewController *presenter=CurrentOverview;
    if(!presenter) {
        for(UIWindow *window in scene.windows) {
            if(window.windowLevel==UIWindowLevelNormal&&!window.hidden&&window.rootViewController) {
                presenter=window.rootViewController;break;
            }
        }
        if(!presenter)presenter=scene.keyWindow.rootViewController;
    }
    while(presenter.presentedViewController)presenter=presenter.presentedViewController;
    UIAlertController *alert=[UIAlertController alertControllerWithTitle:@"无法操作此 App" message:message preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"好" style:UIAlertActionStyleDefault handler:nil]];
    [presenter presentViewController:alert animated:NO completion:nil];
}

- (void)restorePlacementsForClose {
    // Global cleanup sweep: any orbit poster/backdrop left in a
    // host branch by an interrupted earlier deck is removed, so
    // residue cannot accumulate across presentations.
    for(LCOrbitTaskPlacement *placement in self.placements) {
        for(UIView *sibling in [placement.parent.subviews copy]) {
            NSString *identifier=sibling.accessibilityIdentifier;
            if([identifier hasPrefix:@"orbit.task.static-poster."]||[identifier isEqualToString:@"orbit.task.backdrop"])
                [sibling removeFromSuperview];
        }
    }
    NSArray *ordered=[self.placements copy];
    for(LCOrbitTaskPlacement *placement in ordered) [placement restore];
    for(LCOrbitTaskPlacement *placement in ordered) [placement restoreConstraints];
}

- (void)removeClosedTaskWithToken:(NSString *)token {
    NSUInteger index=NSNotFound;
    for(NSUInteger candidate=0;candidate<self.tasks.count;candidate++)
        if([self.tasks[candidate][@"token"] isEqual:token]){index=candidate;break;}
    if(index==NSNotFound)return;

    UIViewController *retiring=self.tasks[index][@"window"];
    if(!retiring.view.hidden)retiring.view.hidden=YES;
    for(LCOrbitTaskCard *card in self.cards)if(card.placement.controller==retiring)card.placement.view.alpha=0;

    NSMutableArray *tasks=[self.tasks mutableCopy];
    [tasks removeObjectAtIndex:index];
    NSMutableArray *cards=[self.cards mutableCopy];
    LCOrbitTaskCard *closed=cards[index];
    [cards removeObjectAtIndex:index];
    [closed.staticPoster removeFromSuperview];
    [closed removeFromSuperview];

    self.tasks=tasks;
    self.cards=cards;
    for(NSUInteger cardIndex=0;cardIndex<cards.count;cardIndex++)((LCOrbitTaskCard *)cards[cardIndex]).index=cardIndex;
    if(index<self.selectedIndex) self.selectedIndex--;
    if(self.selectedIndex>=cards.count)self.selectedIndex=cards.count?cards.count-1:0;

    if(!cards.count) {
        if(!self.emptyLabel) {
            UILabel *empty=[UILabel new];empty.accessibilityIdentifier=@"orbit.task.empty";empty.text=@"没有正在运行的 App";empty.textAlignment=NSTextAlignmentCenter;empty.font=[UIFont systemFontOfSize:15 weight:UIFontWeightMedium];empty.textColor=[UIColor.whiteColor colorWithAlphaComponent:.82];[self.view addSubview:empty];self.emptyLabel=empty;
        }
        self.laidOutBounds=CGRectNull;
        self.pages.alpha=0;
        self.focalLockBadge.alpha=0;self.focalLockBadge.hidden=YES;
        if(self.killAllButton)self.killAllButton.alpha=1;
        if(self.emptyLabel)self.emptyLabel.alpha=1;
        [self.view setNeedsLayout];
        [self.view layoutIfNeeded];
        return;
    }

    self.laidOutBounds=CGRectNull;
    self.selectedIndex=MIN(self.selectedIndex,cards.count-1);
    self.pages.alpha=1;
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    [self updateDeck];
    [self updateLiveGeometry];
}

- (void)viewWillTransitionToSize:(CGSize)size withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator { [LCOrbitTaskSwitcher dismiss];[super viewWillTransitionToSize:size withTransitionCoordinator:coordinator]; }
- (void)applicationChanged:(NSNotification *)notification {
    if([notification.name isEqualToString:UIApplicationDidBecomeActiveNotification]||
       [notification.name isEqualToString:UISceneDidActivateNotification]) {
        // Ignore the activation that immediately follows presentation;
        // only a deck carried across a background cycle is stale.
        if(CACurrentMediaTime()-self.presentedAt<1.0)return;
    }
    UIViewController *exitedWindow=notification.userInfo[@"exitedWindow"];
    if(exitedWindow&&![LCOrbitTaskSwitcher isPresentingWindow:exitedWindow])return;
    [LCOrbitTaskSwitcher dismiss];
}
- (void)animateEntrance {
    if(UIAccessibilityIsReduceMotionEnabled())return;
    NSInteger popMode=TaskPopMode();
    if(self.selectedIndex>=self.cards.count)self.selectedIndex=self.cards.count?self.cards.count-1:0;
    LCOrbitTaskCard *card=self.cards.count?self.cards[self.selectedIndex]:nil;
    BOOL fromApp=card.placement&&!card.placement.hidden&&self.selectedIndex<self.tasks.count&&[self.tasks[self.selectedIndex][@"active"] boolValue];
    // From a guest, the backdrop starts opaque: fading it in over
    // the still-visible live guest double-imaged the shrinking
    // poster against the fullscreen app (entrance flicker).
    [self setBackdropAlpha:fromApp?1:0];
    [self setDockVisible:NO];
    self.killAllButton.alpha=0;
    self.killAllButton.transform=CGAffineTransformMakeTranslation(0,12);
    self.emptyLabel.alpha=0;
    self.emptyLabel.transform=CGAffineTransformMakeTranslation(0,12);
    self.focalLockBadge.alpha=0;
    for(LCOrbitTaskCard *other in self.cards) {
        other.alpha=0;
        other.placement.view.alpha=other==card&&fromApp?1:0;
    }
    if(fromApp) {
        [self alignPreviewOfCard:card toFrame:[self expandedFrameForCard:card]];
    } else {
        for(LCOrbitTaskCard *other in self.cards)
            other.transform=CGAffineTransformConcat(CGAffineTransformScale(other.restingTransform,.97,.97),CGAffineTransformMakeTranslation(0,12));
    }
    [self updateLiveGeometry];
    if(fromApp)card.placement.view.layer.cornerRadius=card.placement.cornerRadius;
    __weak typeof(self) weakSelf=self;
    UISpringTimingParameters *timing=[[UISpringTimingParameters alloc] initWithDampingRatio:.88];
    // The "off" setting still has to put the switcher on screen, it just does it
    // without a visible transition.
    UIViewPropertyAnimator *animator=[[UIViewPropertyAnimator alloc] initWithDuration:popMode==2?.01:.32 timingParameters:timing];
    self.entranceAnimator=animator;
    [animator addAnimations:^{
        LCOrbitTaskOverviewController *owner=weakSelf;
        [owner setBackdropAlpha:1];
        owner.killAllButton.alpha=1;
        owner.killAllButton.transform=CGAffineTransformIdentity;
        owner.emptyLabel.alpha=1;
        owner.emptyLabel.transform=CGAffineTransformIdentity;
        [owner setDockVisible:YES];
        [owner updateDeck];
        for(LCOrbitTaskPlacement *placement in owner.placements)placement.view.alpha=1;
        [owner updateLiveGeometry];
    }];
    __weak UIViewPropertyAnimator *weakAnimator=animator;
    [animator addCompletion:^(UIViewAnimatingPosition position){
        LCOrbitTaskOverviewController *owner=weakSelf;
        if(!owner||owner.entranceAnimator!=weakAnimator)return;
        owner.entranceAnimator=nil;
        if(position!=UIViewAnimatingPositionEnd&&!owner.restoring&&!owner.transitioning&&CurrentOverview==owner) {
            // Interrupted entrance must not leave alpha-0 cards /
            // backdrop / kill-all behind (grey deck, no exit).
            [owner setBackdropAlpha:1];owner.killAllButton.alpha=1;
            owner.killAllButton.transform=CGAffineTransformIdentity;
            owner.emptyLabel.alpha=1;owner.emptyLabel.transform=CGAffineTransformIdentity;
            for(LCOrbitTaskCard *card in owner.cards)card.alpha=1;
            for(LCOrbitTaskPlacement *placement in owner.placements)placement.view.alpha=1;
            [owner updateDeck];[owner updateLiveGeometry];
        }
    }];
    [animator startAnimation];
}
- (void)animateReflowFromFrames:(NSDictionary<NSString *,NSValue *> *)frames {
    if(!frames.count||!self.cards.count)return;
    [self finishEntrance];
    BOOL moved=NO;
    for(LCOrbitTaskCard *card in self.cards) {
        if(card.index>=self.tasks.count)continue;
        NSString *token=self.tasks[card.index][@"token"];
        NSValue *previous=token?frames[token]:nil;
        if(!previous)continue;
        CGRect current=[card.preview convertRect:card.preview.bounds toView:self.view];
        if(CGRectEqualToRect(current,previous.CGRectValue))continue;
        [self alignPreviewOfCard:card toFrame:previous.CGRectValue];
        moved=YES;
    }
    if(!moved)return;
    [self updateLiveGeometry];
    UISpringTimingParameters *timing=[[UISpringTimingParameters alloc] initWithDampingRatio:.90];
    UIViewPropertyAnimator *animator=[[UIViewPropertyAnimator alloc] initWithDuration:.26 timingParameters:timing];
    self.entranceAnimator=animator;
    __weak typeof(self) weakSelf=self;
    [animator addAnimations:^{[weakSelf updateDeck];[weakSelf updateLiveGeometry];}];
    __weak UIViewPropertyAnimator *weakAnimator=animator;
    [animator addCompletion:^(UIViewAnimatingPosition position){
        LCOrbitTaskOverviewController *owner=weakSelf;
        if(!owner||owner.entranceAnimator!=weakAnimator)return;
        owner.entranceAnimator=nil;
        if(position!=UIViewAnimatingPositionEnd&&!owner.restoring&&!owner.transitioning) {
            [owner updateDeck];[owner updateLiveGeometry];
        }
    }];
    [animator startAnimation];
}
- (void)finishEntrance {
    UIViewPropertyAnimator *animator=self.entranceAnimator;
    if(animator.state==UIViewAnimatingStateActive) {
        [animator stopAnimation:NO];
        [animator finishAnimationAtPosition:UIViewAnimatingPositionEnd];
    }
    if(self.entranceAnimator==animator)self.entranceAnimator=nil;
}
- (void)animateDismissWithCompletion:(void (^)(void))completion {
    if(self.restoring){completion();return;}
    if(self.transitioning) {
        // A stuck/interrupted transition must never block leaving
        // the deck: finish it instantly, then dismiss normally.
        UIViewPropertyAnimator *animator=self.transitionAnimator;
        if(animator.state==UIViewAnimatingStateActive) {
            [animator stopAnimation:NO];
            [animator finishAnimationAtPosition:UIViewAnimatingPositionEnd];
        }
        self.transitionAnimator=nil;
        self.transitioning=NO;
        self.pages.scrollEnabled=YES;
        if(self.restoring||CurrentOverview!=self){completion();return;}
    }
    [self finishEntrance];
    [self stopRebound];
    [self runTransitionWithDuration:.26 damping:.92 velocity:0 animations:^{
        [self setBackdropAlpha:0];
        [self setDockVisible:NO];
        self.focalLockBadge.alpha=0;
        self.killAllButton.alpha=0;
        self.killAllButton.transform=CGAffineTransformMakeTranslation(0,12);
        self.emptyLabel.alpha=0;
        self.emptyLabel.transform=CGAffineTransformMakeTranslation(0,12);
        self.pages.alpha=0;
        for(LCOrbitTaskCard *card in self.cards) {
            card.transform=CGAffineTransformConcat(CGAffineTransformScale(card.restingTransform,.97,.97),CGAffineTransformMakeTranslation(0,12));
            // card.alpha drives static-poster/shadow alpha in
            // updateLiveGeometry; pages.alpha alone let it write
            // them back to full opacity mid-exit (ghost flash).
            card.alpha=0;
            card.placement.view.alpha=0;
            // Host-layer siblings are not under pages, so pages.alpha
            // cannot fade them: static posters and placement shadows
            // stayed fully opaque through the exit animation and
            // flashed as a ghost after the deck was gone.
            if(card.staticPoster){card.preview.alpha=0;card.staticPoster.alpha=0;}
            if(card.placement)card.placement.shadow.alpha=0;
        }
        [self updateLiveGeometry];
    } completion:completion];
}
- (void)validateTasks:(CADisplayLink *)link {
    if(self.restoring||link.timestamp-self.lastValidation<.8)return;
    // Lost scroll-end callback: scrollingDeck stuck YES with no
    // finger, no deceleration and no glide would skip layout and
    // validation forever. Clear only the flag; a real swipe/glide
    // (dragging/decelerating/tracking/glideLink/pending glide)
    // never reaches this.
    if(self.scrollingDeck&&!self.pages.dragging&&!self.pages.decelerating&&
       !self.pages.isTracking&&!self.glideLink&&!self.hasPendingGlide) {
        self.scrollingDeck=NO;[self.view setNeedsLayout];
    }
    // Never validate mid-swipe: the running-task scan and recursive
    // layer-input walk land as a visible hitch. It runs right after
    // the deck settles instead.
    if(self.scrollingDeck||self.pages.dragging||self.pages.decelerating||self.draggingCard||self.reboundingCard)return;
    self.lastValidation=link.timestamp;
    if(![LCOrbitMultitask usesAdaptiveSwitcher]||[LCOrbitMultitask usesNativeTaskWindows]||![LCOrbitMultitask isManagingWindows]||!CGRectEqualToRect(self.hostScene.coordinateSpace.bounds,self.sceneBounds)){[LCOrbitTaskSwitcher dismiss];return;}
    // Empty deck: nothing to validate against, skip the scan.
    if(self.tasks.count) {
        NSArray *running=self.apps?[LCOrbitMultitask runningTasksForApps:self.apps]:[LCOrbitMultitask runningTasks];
        NSMutableDictionary *runningByToken=[NSMutableDictionary dictionaryWithCapacity:running.count];
        for(NSDictionary *current in running)
            if(current[@"token"])runningByToken[current[@"token"]]=current[@"window"]?:[NSNull null];
        for(NSDictionary *task in self.tasks) {
            id token=task[@"token"];
            id runningWindow=token?runningByToken[token]:nil;
            BOOL exists=token&&(runningWindow==task[@"window"]||
                                (!task[@"window"]&&runningWindow==[NSNull null]));
            if(!exists){[LCOrbitTaskSwitcher dismiss];return;}
        }
    }
    for(LCOrbitTaskPlacement *placement in self.placements) {
        if(TaskUsesPiP(placement.controller)||placement.view.superview!=placement.parent){[LCOrbitTaskSwitcher dismiss];return;}
        [placement suppressLayerInput];
    }
    if(!self.transitioning&&!self.draggingCard) {
        // Periodic grey-deck self-heal (covers the one-shot 0.45s
        // heal being skipped while a transition was running):
        // in a settled deck every placement branch and chrome
        // element must be visible.
        if(!self.transitioning)[self setBackdropAlpha:1];
        if(self.emptyLabel&&self.emptyLabel.alpha<1)self.emptyLabel.alpha=1;
        if(self.cards.count&&self.pages.alpha<1)self.pages.alpha=1;
        for(LCOrbitTaskCard *card in self.cards) {
            if(card.alpha<1)card.alpha=1;
            // Settled deck: preview/poster/placeholder must be
            // visible; a stale hidden/faded poster left title-only
            // cards over the backdrop.
            if(card.preview.alpha<1)card.preview.alpha=1;
            if(card.preview.hidden)card.preview.hidden=NO;
            if(card.centerIcon&&card.centerIcon.superview==card.preview&&(!card.placement||card.hasCachedPoster)) {
                if(card.centerIcon.hidden)card.centerIcon.hidden=NO;
                if(card.centerIcon.alpha<1)card.centerIcon.alpha=1;
            }
        }
        // Do NOT unhide placement surfaces here: cards with a
        // poster intentionally hide the live surface, and this
        // 1s heal re-showed it under the backdrop every second
        // (background flashing) until the next geometry pass.
        // Re-run geometry instead: it re-asserts poster/live
        // visibility, clipping and transforms if the host layout
        // reset a placement mid-deck (overflow past the card).
        [self updateLiveGeometry];
    }
}
- (void)stopAndRestore { [self stopAndRestoreActivatingWindow:nil]; }
- (void)stopAndRestoreActivatingWindow:(id)window {
    // Idempotent cleanup: a second dismiss must still remove a
    // leftover backdrop/posters and restore placements instead of
    // returning early and leaving the grey deck over the host.
    if(self.restoring&&!self.backdrop&&!self.hostBackdrops.count&&!self.placements.count)return;
    self.restoring=YES;[self.displayLink invalidate];self.displayLink=nil;[NSNotificationCenter.defaultCenter removeObserver:self];
    [self.entranceAnimator stopAnimation:YES];self.entranceAnimator=nil;
    [self.returnAnimator stopAnimation:YES];self.returnAnimator=nil;[self stopDeckGlide];self.pendingReturnVelocity=0;self.hasPendingGlide=NO;
    [self.transitionAnimator stopAnimation:YES];self.transitionAnimator=nil;
    [self.reboundAnimator stopAnimation:YES];self.reboundAnimator=nil;
    // Static posters/shadows are host-layer siblings: hide and
    // remove them first, restore placements while the opaque
    // backdrop still covers the host, and only then drop the
    // backdrop. Removing the backdrop first exposed every guest
    // branch at card geometry for a frame (exit ghost).
    for(LCOrbitTaskCard *card in self.cards) {
        card.staticPoster.hidden=YES;card.staticPoster.alpha=0;
        [card.staticPoster removeFromSuperview];
        card.staticPoster=nil;
        [card.cachedPosterView removeFromSuperview];
        if(card.placement){card.placement.shadow.hidden=YES;card.placement.shadow.alpha=0;}
    }
    NSArray *ordered=[self.placements copy];
    for(LCOrbitTaskPlacement *placement in ordered) [placement restore];
    for(LCOrbitTaskPlacement *placement in ordered) [placement restoreConstraints];
    if(window) {
        // Activation handoff: restore() puts the PREVIOUS guest
        // back visible fullscreen and the selected guest hidden,
        // so dismissing before orbit_activate flashed the old app
        // for a frame. Force final visibility to the activation
        // result instead: selected visible, everyone else hidden.
        for(LCOrbitTaskPlacement *placement in ordered) {
            BOOL selected=placement.controller==window;
            placement.view.hidden=!selected;
            placement.view.alpha=selected?1:0;
        }
    }
    [self.backdrop removeFromSuperview];self.backdrop=nil;for(UIView *backdrop in self.hostBackdrops)[backdrop removeFromSuperview];[self.hostBackdrops removeAllObjects];
    for(LCOrbitTaskPlacement *placement in ordered)if(placement.firstResponder && !placement.hidden) [placement.firstResponder becomeFirstResponder];
    // Keep every task guarded until visibility and input have been restored.
    [self.placements removeAllObjects];
}
- (void)dealloc { [self.displayLink invalidate];[NSNotificationCenter.defaultCenter removeObserver:self]; }
@end

@implementation LCOrbitTaskSwitcher
+ (BOOL)isTaskLocked:(NSDictionary *)task { return TaskIsLocked(task); }
+ (void)setTaskLocked:(BOOL)locked forTask:(NSDictionary *)task {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ [self setTaskLocked:locked forTask:task]; });
        return;
    }
    TaskSetLocked(locked,task);
    if(CurrentOverview) {
        [CurrentOverview syncKeepAliveForLockedTasks];
        for(LCOrbitTaskCard *card in CurrentOverview.cards)
            [CurrentOverview refreshLockStateForCard:card];
        [CurrentOverview updateDeck];
    } else {
        // No deck on screen (side-bar menu): drive keep-alive from the
        // running-task scan alone, same rule as the deck sync.
        BOOL anyLocked=NO;
        if(TaskLockedIdentities().count)
            for(NSDictionary *running in [LCOrbitMultitask runningTasks])
                if(TaskIsLocked(running)){anyLocked=YES;break;}
        LCOrbitPreferences *preferences=[LCOrbitStorage preferences];
        NSString *enabledKey=[LCOrbitStorage key:@"keepAliveEnabled" forModule:@"LCFloatingMenu"];
        BOOL changed=NO;
        id storedEnabled=[preferences objectForKey:enabledKey];
        if(!storedEnabled||[storedEnabled boolValue]!=anyLocked) {
            [preferences setObject:@(anyLocked) forKey:enabledKey];changed=YES;
        }
        if(anyLocked) {
            NSString *minutesKey=[LCOrbitStorage key:@"keepAliveMinutes" forModule:@"LCFloatingMenu"];
            if(![[preferences objectForKey:minutesKey] isEqual:@0]) {
                [preferences setObject:@0 forKey:minutesKey];changed=YES;
            }
            NSString *watchdogKey=[LCOrbitStorage key:@"keepAliveWatchdog" forModule:@"LCFloatingMenu"];
            if(![[preferences objectForKey:watchdogKey] boolValue]) {
                [preferences setObject:@YES forKey:watchdogKey];changed=YES;
            }
            [[LCOrbitKeepAlive shared] installObservers];
        }
        if(changed)[preferences synchronize];
        [[LCOrbitKeepAlive shared] refreshConfiguration];
    }
}
+ (BOOL)presentInScene:(UIWindowScene *)scene error:(NSError **)error {
    return [self presentInScene:scene apps:nil launchHandler:nil error:error];
}
+ (BOOL)presentInScene:(UIWindowScene *)scene apps:(NSArray<NSDictionary *> * _Nullable)apps launchHandler:(void (^ _Nullable)(NSDictionary *))handler error:(NSError **)error {
    return [self presentInScene:scene apps:apps dockIconSize:48 iconProvider:nil launchHandler:handler error:error];
}
+ (BOOL)presentInScene:(UIWindowScene *)scene apps:(NSArray<NSDictionary *> *)apps dockIconSize:(CGFloat)size
          iconProvider:(LCOrbitTaskDockIconProvider)provider launchHandler:(void (^)(NSDictionary *))handler error:(NSError **)error {
    return [self presentInScene:scene apps:apps dockIconSize:size iconProvider:provider launchHandler:handler
                     focusToken:nil excludedToken:nil restoredDock:NO error:error];
}
+ (BOOL)presentInScene:(UIWindowScene *)scene apps:(NSArray *)apps dockIconSize:(CGFloat)size
          iconProvider:(LCOrbitTaskDockIconProvider)provider launchHandler:(void (^)(NSDictionary *))handler
           focusToken:(NSString *)focusToken excludedToken:(NSString *)excludedToken
          restoredDock:(BOOL)restoredDock error:(NSError **)error {
    if(!NSThread.isMainThread||!scene||scene.activationState!=UISceneActivationStateForegroundActive||![LCOrbitMultitask usesAdaptiveSwitcher]||[LCOrbitMultitask usesNativeTaskWindows]||![LCOrbitMultitask isManagingWindows]) {
        if(error)*error=[NSError errorWithDomain:@"LCOrbitTaskSwitcher" code:1 userInfo:@{NSLocalizedDescriptionKey:@"请在当前 LC 窗口启用原生自适应多任务后打开任务切换。"}];return NO;
    }
    // A leftover grey launch cover must not fake a successful
    // presentation (double-tap did nothing for up to 30s): stop it
    // and present the deck normally.
    if(ActiveLaunchCover.launchWindow.windowScene==scene)[ActiveLaunchCover stop];
    [self dismiss];NSMutableArray *tasks=[NSMutableArray array];
    for(NSDictionary *task in (apps?[LCOrbitMultitask runningTasksForApps:apps]:[LCOrbitMultitask runningTasks])) {
        UIViewController *controller=task[@"window"];
        if([task[@"native"] boolValue]||![controller isKindOfClass:UIViewController.class]||![task[@"token"] isKindOfClass:NSString.class])continue;
        if([task[@"token"] isEqual:excludedToken])continue;
        if(controller.isViewLoaded&&controller.view.superview&&controller.view.window.windowScene==scene)[tasks addObject:task];
    }
    // No background tasks is still a valid card page (host/grid double-tap):
    // present the empty overview ("没有正在运行的 App" + 一键退出, tap
    // blank to dismiss) instead of silently staying on the host page.
    BOOL activePreviewOnly=TaskActivePreviewOnly();
    // On-screen truth first (see TaskViewIsEffectivelyVisible): the topmost
    // substantially visible task is the app the user is using, even when
    // the tracked ActiveWindow still names the previously used app.
    UIViewController *liveWindow=nil;
    CGFloat liveFraction=0;
    NSTimeInterval liveRecency=0;
    BOOL liveHasResponder=NO;
    for(NSDictionary *task in tasks) {
        UIViewController *candidate=task[@"window"];
        UIView *view=candidate.isViewLoaded?candidate.view:nil;
        CGFloat fraction=TaskViewVisibleFraction(view,scene);
        // A windowed/PiP-sized current app covers far less than the old
        // 25% threshold; anything genuinely on screen counts, and the
        // stacking order decides which visible task is on top.
        if(fraction<=.05)continue;
        NSTimeInterval recency=[task[@"lastActivated"] doubleValue];
        BOOL hasResponder=TaskFirstResponder(view)!=nil;
        BOOL take=NO;
        if(!liveWindow)take=YES;
        else if(hasResponder!=liveHasResponder)take=hasResponder;
        else {
            NSComparisonResult order=TaskViewStackingCompare(view,liveWindow.view);
            if(order==NSOrderedDescending)take=YES;
            else if(order==NSOrderedSame) {
                if(candidate==[LCOrbitMultitask activeWindow]&&liveWindow!=[LCOrbitMultitask activeWindow])take=YES;
                else if(recency>liveRecency)take=YES;
                else if(recency==liveRecency&&fraction>liveFraction)take=YES;
            }
        }
        if(take){liveWindow=candidate;liveFraction=fraction;liveRecency=recency;liveHasResponder=hasResponder;}
    }
    if(!liveWindow) {
        // Nothing on screen (entered from the host home): the most
        // recently used app is the current one, not the oldest task.
        NSTimeInterval bestRecency=0;
        for(NSDictionary *task in tasks) {
            NSTimeInterval recency=[task[@"lastActivated"] doubleValue];
            if(recency>bestRecency){bestRecency=recency;liveWindow=task[@"window"];}
        }
    }
    if(!liveWindow) {
        liveWindow=[LCOrbitMultitask activeWindow];
        BOOL isTracked=NO;
        for(NSDictionary *task in tasks)if(task[@"window"]==liveWindow){isTracked=YES;break;}
        if(!isTracked) {
            liveWindow=nil;
            for(NSDictionary *task in tasks)if([task[@"active"] boolValue]){liveWindow=task[@"window"];break;}
        }
    }
    // Native order is most-recently-used first. Stable insertion sort
    // by lastActivated descending (task counts are small), so the
    // deck order matches the system switcher instead of the raw
    // running-task enumeration order.
    for(NSUInteger i=1;i<tasks.count;i++) {
        NSDictionary *task=tasks[i];
        NSTimeInterval recency=[task[@"lastActivated"] doubleValue];
        NSUInteger j=i;
        while(j>0&&[tasks[j-1][@"lastActivated"] doubleValue]<recency) {
            tasks[j]=tasks[j-1];j--;
        }
        tasks[j]=task;
    }
    NSUInteger liveIndex=NSNotFound;
    for(NSUInteger index=0;index<tasks.count;index++)
        if(tasks[index][@"window"]==liveWindow){liveIndex=index;break;}
    // Current app is the most recent one. Move it to the head of the
    // recency list first; the deck ordering below then mirrors that
    // list into the system switcher's left-to-right order.
    if(liveIndex!=NSNotFound&&liveIndex>0) {
        NSDictionary *liveTask=tasks[liveIndex];
        [tasks removeObjectAtIndex:liveIndex];
        [tasks insertObject:liveTask atIndex:0];
        liveIndex=0;
    }
    for(NSUInteger index=0;index<tasks.count;index++) {
        BOOL isLive=tasks[index][@"window"]==liveWindow;
        if([tasks[index] isKindOfClass:NSMutableDictionary.class])
            ((NSMutableDictionary *)tasks[index])[@"active"]=@(isLive);
    }
    BOOL gridPresentation=[LCOrbitMultitask taskSwitcherPresentation]==1;
    if(!gridPresentation&&tasks.count>1) {
        // Native iOS deck runs oldest on the left to newest on the
        // right: the current app is the rightmost, frontmost card,
        // with older cards compressed behind it peeking out on the
        // left, and swiping right reveals older apps. Keeping the
        // recency list as-is put the current app at index 0 with
        // older cards to its right in front of it, i.e. the current
        // card ended up underneath its neighbor -- left/right and
        // layering both mirrored versus the system switcher.
        // Reversing the list makes index increase with recency, so
        // the existing asymmetric geometry (passed cards compress
        // behind on the left, later cards overlap in front on the
        // right, z-order monotonic in index) matches native, and
        // the current app lands last: selected and topmost.
        for(NSUInteger low=0,high=tasks.count-1;low<high;low++,high--) {
            NSDictionary *task=tasks[low];
            tasks[low]=tasks[high];
            tasks[high]=task;
        }
    }
    // Rotation back to portrait can leave guest views with stale
    // landscape frames / hidden state; placements captured from that
    // geometry render as grey cards with no content. Re-layout and
    // re-activate the tracked current guest at the current size first.
    [LCOrbitMultitask refreshPresentation];
    NSMutableArray *placements=[NSMutableArray array];
    for(NSDictionary *task in tasks)if(!TaskUsesPiP(task[@"window"]) &&
            (!activePreviewOnly || task[@"window"]==liveWindow)) {
        LCOrbitTaskPlacement *placement=[[LCOrbitTaskPlacement alloc] initWithController:task[@"window"]];
        [placements addObject:placement];
    }
    LCOrbitTaskOverviewController *controller=[LCOrbitTaskOverviewController new];controller.hostScene=scene;controller.tasks=tasks;controller.apps=[apps copy];controller.launchHandler=handler;controller.placements=placements;controller.sceneBounds=scene.coordinateSpace.bounds;
    controller.gridPresentation=gridPresentation;
    controller.activePreviewOnly=activePreviewOnly;
    controller.initialDockVisible=restoredDock;
    controller.dockIconSize=MIN(50,MAX(24,size));
    controller.dockBottomGap=TaskDockBottomGap();
    controller.iconProvider=provider;
    // Deck order is oldest-to-newest, so the current app (head of
    // the recency list) is the last card; grid keeps it first.
    controller.selectedIndex=(!gridPresentation&&tasks.count)?tasks.count-1:0;
    if(focusToken)for(NSUInteger index=0;index<tasks.count;index++)if([tasks[index][@"token"] isEqual:focusToken]){controller.selectedIndex=index;break;}
    controller.presentedAt=CACurrentMediaTime();
    CurrentOverview=controller;OverviewWindow=[[UIWindow alloc] initWithWindowScene:scene];OverviewWindow.accessibilityIdentifier=@"orbit.task.overview";OverviewWindow.backgroundColor=UIColor.clearColor;OverviewWindow.opaque=NO;OverviewWindow.windowLevel=UIWindowLevelNormal+80;OverviewWindow.rootViewController=controller;
    [controller installBackdrop];
    OverviewWindow.hidden=NO;[controller.view setNeedsLayout];[controller.view layoutIfNeeded];
    if(controller.cards.count&&controller.stride>0) {
        controller.pages.contentOffset=CGPointMake((controller.selectedIndex/MAX((NSUInteger)1,controller.cardsPerPage))*controller.stride,0);
        [controller updateDeck];
    }
    if(!restoredDock&&!focusToken)[controller animateEntrance];
    // Self-heal once the entrance settles: if a lifecycle/rotation
    // pass re-hid a guest branch or left a placement alpha at 0, the
    // deck stayed grey with only labels showing. Re-assert live
    // visibility + geometry a beat later (no-op when already fine).
    __weak LCOrbitTaskOverviewController *weakController=controller;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.45*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        LCOrbitTaskOverviewController *owner=weakController;
        if(!owner||CurrentOverview!=owner||owner.restoring||owner.transitioning)return;
        for(LCOrbitTaskPlacement *placement in owner.placements) {
            for(UIView *ancestor=placement.view;ancestor&&![ancestor isKindOfClass:UIWindow.class];ancestor=ancestor.superview) {
                ancestor.hidden=NO;
                if(ancestor.alpha<1)ancestor.alpha=1;
            }
            if(placement.parent)[placement.parent bringSubviewToFront:placement.view];
            [placement.view setNeedsLayout];
            [placement.view layoutIfNeeded];
            [placement.view.layer setNeedsDisplay];
        }
        [owner updateDeck];
        [owner updateLiveGeometry];
    });
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification,controller.cards.count?controller.cards[controller.selectedIndex]:controller.dock);
    [NSNotificationCenter.defaultCenter postNotificationName:@"LCOrbitTaskSwitcherDidPresentNotification" object:nil];
    return YES;
}
+ (BOOL)isPresenting {
    return CurrentOverview!=nil && OverviewWindow!=nil && !OverviewWindow.hidden;
}
+ (void)dismiss {
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self dismiss];});return;}
    LCOrbitTaskOverviewController *controller=CurrentOverview;if(!controller)return;
    // Never bail out on `restoring`: that left OverviewWindow and
    // the backdrop on screen (grey page, exit does nothing).
    // Restore placements while the opaque backdrop still covers
    // the host: hiding the overview window first exposed every
    // guest branch at card geometry for a frame (exit ghost).
    [controller stopAndRestore];
    [controller dismissViewControllerAnimated:NO completion:nil];OverviewWindow.hidden=YES;OverviewWindow.rootViewController=nil;OverviewWindow=nil;CurrentOverview=nil;
    [NSNotificationCenter.defaultCenter postNotificationName:@"LCOrbitTaskSwitcherDidDismissNotification" object:nil];
}
+ (void)dismissForActivatingWindow:(id)window {
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self dismissForActivatingWindow:window];});return;}
    LCOrbitTaskOverviewController *controller=CurrentOverview;if(!controller)return;
    // The expanded poster stays as the native snapshot cover
    // while the selected scene activates underneath; removing it
    // in the same turn exposed the previous guest / blank live
    // surface for a frame. Brief cover, then restore with the
    // activation visibility override.
    controller.transitioning=YES;controller.pages.scrollEnabled=NO;
    __weak LCOrbitTaskOverviewController *weakController=controller;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.12*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(CurrentOverview!=weakController)return;
        [weakController stopAndRestoreActivatingWindow:window];
        [weakController dismissViewControllerAnimated:NO completion:nil];
        OverviewWindow.hidden=YES;OverviewWindow.rootViewController=nil;OverviewWindow=nil;CurrentOverview=nil;
        [NSNotificationCenter.defaultCenter postNotificationName:@"LCOrbitTaskSwitcherDidDismissNotification" object:nil];
    });
}
+ (void)dismissAnimated {
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self dismissAnimated];});return;}
    LCOrbitTaskOverviewController *controller=CurrentOverview;
    if(!controller)return;
    __weak LCOrbitTaskOverviewController *weakController=controller;
    [controller animateDismissWithCompletion:^{
        // A newer overview may have replaced this one mid-animation;
        // never dismiss the replacement.
        if(CurrentOverview==weakController)[self dismiss];
    }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.7*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(CurrentOverview==weakController)[self dismiss];
    });
}
+ (void)dismissAnimatedWithHome {
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self dismissAnimatedWithHome];});return;}
    LCOrbitTaskOverviewController *controller=CurrentOverview;if(!controller){[LCOrbitMultitask showHome];return;}
    __block BOOL finished=NO;
    __weak LCOrbitTaskOverviewController *weakController2=controller;
    [controller animateDismissWithCompletion:^{
        if(finished)return;finished=YES;
        if(CurrentOverview&&CurrentOverview!=weakController2)return;
        [self dismiss];[LCOrbitMultitask showHome];
    }];
    // Hard fallback: if the dismiss animation is interrupted and
    // its completion never runs, force-close and go home anyway.
    __weak LCOrbitTaskOverviewController *weakController=controller;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(0.7*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if(finished||CurrentOverview!=weakController)return;
        finished=YES;
        [self dismiss];[LCOrbitMultitask showHome];
    });
}
+ (NSUUID *)dockLaunchTokenForApp:(NSDictionary *)app {
    return SameGuest(ActiveLaunchCover.app,app)?ActiveLaunchCover.token:nil;
}
+ (void)beginDockLaunch:(NSUUID *)token {
    if(token&&[ActiveLaunchCover.token isEqual:token])[ActiveLaunchCover begin];
}
+ (void)cancelDockLaunch:(NSUUID *)token {
    if(token&&[ActiveLaunchCover.token isEqual:token])[ActiveLaunchCover stop];
}
+ (BOOL)isPresentingWindow:(UIViewController *)window {
    if(!window)return NO;
    // Icon-only cards are still part of the overview even though they don't
    // borrow the live scene. Preserve task-exit ownership and notifications.
    for(NSDictionary *task in CurrentOverview.tasks)if(task[@"window"]==window)return YES;
    return NO;
}
@end
