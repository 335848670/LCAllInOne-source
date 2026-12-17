// LCSimpleBall — simple AssistiveTouch-style floating ball,
// rewritten following the reference LCOrbit plugin's own
// architecture (read-only analysis of the user's dylib):
//   * LCOrbitPassThroughWindow: a dedicated pass-through
//     overlay UIWindow bound to the foreground scene
//     (foregroundScene/hostScene + activationState,
//     mountModule:inScene:, attachToHostWindows), whose
//     hitTest:withEvent: returns only the orb/panel and nil
//     everywhere else, so page touches pass through;
//   * FMHitButton: the orb is a UIButton subclass handling
//     touchesBegan/Moved/Ended + pointInside itself;
//   * goHome/orbitShowHome + minimizeWindow +
//     LCLaunchInMultitaskMode/LCMultitaskMode for returning
//     home while the guest keeps running.
// Only the simple ball is kept: single tap = minimize +
// home (background-kept, never terminates), double tap =
// background tasks (switch / close one / close all),
// long-press = settings, drag = move + edge snap.
// No wheel, dock, drawer, keep-alive, plugin center.
// Exact mount/gesture details from disassembly of the
// reference: windowLevel = UIWindowLevelNormal + 75, shown
// with setHidden:NO only (never makeKeyAndVisible), root VC
// + full-bounds LCOrbitPassThroughView container
// (autoresizingMask 18) whose hitTest returns nil when the
// hit is the container itself, orb = [FMHitButton
// buttonWithType:0] with addTarget touchDown/touchUpInside
// and a UIPanGestureRecognizer (delaysTouchesBegan/Ended NO,
// cancelsTouchesInView YES); FMHitButton touches only record
// timestamps and call super. Foreground scene = first
// UIWindowScene with activationState == 0. The constructor
// starts the core only when NOT a live (guest) process;
// multitask guests live in the host process, so the ball
// covers them there. Pure C + ObjC runtime, only libobjc +
// libSystem linked.

typedef struct objc_class *Class;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef void *IMP;
typedef unsigned char BOOL;
typedef long NSInteger;
typedef unsigned long NSUInteger;
typedef double CGFloat;
#define YES 1
#define NO 0
#define NULL ((void *)0)
typedef struct { CGFloat width; CGFloat height; } CGSize;
typedef struct { CGFloat x; CGFloat y; } CGPoint;
typedef struct { CGPoint origin; CGSize size; } CGRect;

extern Class objc_getClass(const char *name);
extern SEL sel_registerName(const char *name);
extern id objc_msgSend(id self, SEL op, ...);
extern Class objc_allocateClassPair(Class superclass, const char *name, long extraBytes);
extern void objc_registerClassPair(Class cls);
extern BOOL class_addMethod(Class cls, SEL name, IMP imp, const char *types);
typedef struct objc_method *Method;
extern Method class_getInstanceMethod(Class cls, SEL name);
extern IMP method_getImplementation(Method m);
extern IMP method_setImplementation(Method m, IMP imp);
extern void *dlsym(void *handle, const char *symbol);
extern const char *class_getName(Class cls);
extern Class class_getSuperclass(Class cls);
typedef struct { id receiver; Class super_class; } ObjCSuper;
// stub libobjc has no objc_msgSendSuper export; resolve at
// runtime (real libobjc on device exports it)
typedef id (*MsgSendSuperFn)(ObjCSuper *super, SEL op, ...);
static MsgSendSuperFn msgSendSuperFn(void) {
    static MsgSendSuperFn fn = NULL;
    if (!fn) fn = (MsgSendSuperFn)dlsym((void *)-2, "objc_msgSendSuper");
    return fn;
}
extern Class object_getClass(id obj);
extern char *strstr(const char *, const char *);
typedef struct dispatch_queue_s *dispatch_queue_t;
extern struct dispatch_queue_s _dispatch_main_q;
extern void dispatch_async_f(dispatch_queue_t q, void *ctx, void (*fn)(void *));

void *memcpy(void *dst, const void *src, unsigned long n) {
    unsigned char *d = dst; const unsigned char *s = src;
    for (unsigned long i = 0; i < n; i++) d[i] = s[i];
    return dst;
}
void *memset(void *dst, int c, unsigned long n) {
    unsigned char *d = dst;
    for (unsigned long i = 0; i < n; i++) d[i] = (unsigned char)c;
    return dst;
}
void *memmove(void *dst, const void *src, unsigned long n) {
    unsigned char *d = dst; const unsigned char *s = src;
    if (d < s) { for (unsigned long i = 0; i < n; i++) d[i] = s[i]; }
    else { for (unsigned long i = n; i > 0; i--) d[i - 1] = s[i - 1]; }
    return dst;
}

static SEL S(const char *n) { return sel_registerName(n); }
static BOOL responds(id o, const char *sel) {
    return o && ((BOOL (*)(id, SEL, SEL))objc_msgSend)(o, S("respondsToSelector:"), S(sel));
}
static id M(id o, const char *sel) {
    return (o && responds(o, sel)) ? ((id (*)(id, SEL))objc_msgSend)(o, S(sel)) : NULL;
}
static id M1(id o, const char *sel, id a) {
    return (o && responds(o, sel)) ? ((id (*)(id, SEL, id))objc_msgSend)(o, S(sel), a) : NULL;
}
static void MV(id o, const char *sel) {
    if (o && responds(o, sel)) ((void (*)(id, SEL))objc_msgSend)(o, S(sel));
}
static void MV1(id o, const char *sel, id a) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, id))objc_msgSend)(o, S(sel), a);
}
static BOOL MB(id o, const char *sel) {
    return (o && responds(o, sel)) ? ((BOOL (*)(id, SEL))objc_msgSend)(o, S(sel)) : NO;
}
static void MVB(id o, const char *sel, BOOL v) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, BOOL))objc_msgSend)(o, S(sel), v);
}
static void MVD(id o, const char *sel, CGFloat v) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, CGFloat))objc_msgSend)(o, S(sel), v);
}
static void MVL(id o, const char *sel, NSInteger v) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, NSInteger))objc_msgSend)(o, S(sel), v);
}
static NSInteger ML(id o, const char *sel) {
    return (o && responds(o, sel)) ? ((NSInteger (*)(id, SEL))objc_msgSend)(o, S(sel)) : 0;
}
static NSUInteger MCount(id o) {
    return (o && responds(o, "count"))
        ? ((NSUInteger (*)(id, SEL))objc_msgSend)(o, S("count")) : 0;
}
static id MAt(id o, NSUInteger i) {
    if (!o || i >= MCount(o) || !responds(o, "objectAtIndex:")) return NULL;
    return ((id (*)(id, SEL, NSUInteger))objc_msgSend)(o, S("objectAtIndex:"), i);
}
static CGRect MRect(id o, const char *sel) {
    CGRect r = {{0, 0}, {0, 0}};
    if (o && responds(o, sel)) r = ((CGRect (*)(id, SEL))objc_msgSend)(o, S(sel));
    return r;
}
static void MVRect(id o, const char *sel, CGRect r) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, CGRect))objc_msgSend)(o, S(sel), r);
}
static id CLS(const char *n) { return (id)objc_getClass(n); }
static id nsstr(const char *s) {
    id c = CLS("NSString");
    return c ? ((id (*)(id, SEL, const char *))objc_msgSend)(c, S("stringWithUTF8String:"), s) : NULL;
}
static id retain(id o) { return o ? M(o, "retain") : NULL; }
static CGRect rectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
    CGRect r; r.origin.x = x; r.origin.y = y; r.size.width = w; r.size.height = h; return r;
}
static BOOL isKind(id o, const char *cls) {
    if (!o) return NO;
    Class c = objc_getClass(cls);
    return c && responds(o, "isKindOfClass:") &&
           ((BOOL (*)(id, SEL, Class))objc_msgSend)(o, S("isKindOfClass:"), c);
}
static id colorRGBA(CGFloat r, CGFloat g, CGFloat b, CGFloat a) {
    id c = CLS("UIColor");
    if (!c || !responds(c, "colorWithRed:green:blue:alpha:")) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        c, S("colorWithRed:green:blue:alpha:"), r, g, b, a);
}
static id sysColor(const char *sel, CGFloat r, CGFloat g, CGFloat b, CGFloat a) {
    id c = M(CLS("UIColor"), sel);
    return c ? c : colorRGBA(r, g, b, a);
}
static void setBg(id v, id color) { if (v && color) MV1(v, "setBackgroundColor:", color); }
static void setCorner(id v, CGFloat radius) {
    id layer = M(v, "layer");
    if (!layer) return;
    MVD(layer, "setCornerRadius:", radius);
    MVB(layer, "setMasksToBounds:", YES);
}
static double nowSeconds(void) {
    id d = M(CLS("NSDate"), "date");
    return d ? ((double (*)(id, SEL))objc_msgSend)(d, S("timeIntervalSince1970")) : 0;
}

// ---- prefs (shared host/guest via LC_HOME_PATH when present) ----
static NSInteger gSizeMode = 1;      // 0 small 1 medium 2 large
static CGFloat gOpacity = 0.85;      // ball opacity
static BOOL gFade = YES;             // idle fade
static NSInteger gTapAction = 1;     // legacy pref, ignored: tap is always back
static NSInteger gSide = 1;          // 0 left, 1 right
static CGFloat gYRatio = 0.45;
static BOOL gPrefsLoaded = NO;

static id prefsPath(void) {
    typedef char *(*GetenvFn)(const char *);
    GetenvFn getenvFn = (GetenvFn)dlsym((void *)-2, "getenv");
    const char *home = getenvFn ? getenvFn("LC_HOME_PATH") : NULL;
    id base = home ? nsstr(home) : NULL;
    if (!base) {
        // NSHomeDirectory via runtime function lookup is overkill;
        // fall back to Documents relative to the app container.
        id fm = M(CLS("NSFileManager"), "defaultManager");
        id urls = fm && responds(fm, "URLsForDirectory:inDomains:")
            ? ((id (*)(id, SEL, NSUInteger, NSUInteger))objc_msgSend)(
                  fm, S("URLsForDirectory:inDomains:"), 9, 1) // NSDocumentDirectory, user
            : NULL;
        id url = MAt(urls, 0);
        base = url ? M(url, "path") : NULL;
        if (base) {
            id dir = M1(base, "stringByAppendingPathComponent:", nsstr("LCSimpleBall"));
            return dir ? M1(dir, "stringByAppendingPathComponent:", nsstr("prefs.plist")) : NULL;
        }
        return NULL;
    }
    id dir = M1(base, "stringByAppendingPathComponent:", nsstr("Documents/LCSimpleBall"));
    return dir ? M1(dir, "stringByAppendingPathComponent:", nsstr("prefs.plist")) : NULL;
}
static void loadPrefs(void) {
    if (gPrefsLoaded) return;
    gPrefsLoaded = YES;
    id path = prefsPath();
    id dict = path && responds(CLS("NSDictionary"), "dictionaryWithContentsOfFile:")
        ? ((id (*)(id, SEL, id))objc_msgSend)(CLS("NSDictionary"),
              S("dictionaryWithContentsOfFile:"), path)
        : NULL;
    if (!dict) return;
    id v;
    v = M1(dict, "objectForKey:", nsstr("size"));
    if (v) gSizeMode = ML(v, "integerValue");
    v = M1(dict, "objectForKey:", nsstr("opacity"));
    if (v && responds(v, "doubleValue"))
        gOpacity = ((double (*)(id, SEL))objc_msgSend)(v, S("doubleValue"));
    v = M1(dict, "objectForKey:", nsstr("fade"));
    if (v) gFade = MB(v, "boolValue");
    v = M1(dict, "objectForKey:", nsstr("tapAction"));
    if (v) gTapAction = ML(v, "integerValue");
    v = M1(dict, "objectForKey:", nsstr("side"));
    if (v) gSide = ML(v, "integerValue");
    v = M1(dict, "objectForKey:", nsstr("yRatio"));
    if (v && responds(v, "doubleValue"))
        gYRatio = ((double (*)(id, SEL))objc_msgSend)(v, S("doubleValue"));
    if (gSizeMode < 0 || gSizeMode > 2) gSizeMode = 1;
    if (gOpacity < 0.3) gOpacity = 0.3;
    if (gOpacity > 1.0) gOpacity = 1.0;
    if (gYRatio < 0.05) gYRatio = 0.05;
    if (gYRatio > 0.95) gYRatio = 0.95;
}
static void savePrefs(void) {
    id path = prefsPath();
    if (!path) return;
    id dir = M(path, "stringByDeletingLastPathComponent");
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (fm && dir && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            dir, YES, NULL, NULL);
    id dict = M(CLS("NSMutableDictionary"), "dictionary");
    id num = CLS("NSNumber");
    if (!dict || !num) return;
    struct { const char *k; double v; } items[] = {
        {"size", (double)gSizeMode}, {"opacity", gOpacity},
        {"fade", gFade ? 1 : 0}, {"tapAction", (double)gTapAction},
        {"side", (double)gSide}, {"yRatio", gYRatio},
    };
    for (int i = 0; i < 6; i++) {
        id n = ((id (*)(id, SEL, double))objc_msgSend)(num, S("numberWithDouble:"), items[i].v);
        if (n && responds(dict, "setObject:forKey:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(dict, S("setObject:forKey:"), n, nsstr(items[i].k));
    }
    if (responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(dict, S("writeToFile:atomically:"), path, YES);
}

// ---- state ----
static id gHelper = NULL;
static id gWindow = NULL;       // pass-through overlay window (LCOrbitPassThroughWindow style)
static id gWindowScene = NULL;  // scene the overlay is bound to
static id gRootView = NULL;     // overlay root view (ball + panels live here)
static id gBall = NULL;
static id gBallInner = NULL;
static id gDim = NULL;
static id gPanel = NULL;
static BOOL gPanelOpen = NO;
static BOOL gHiddenSession = NO;
static BOOL gInstalled = NO;
static double gSuppressTapUntil = 0;
static BOOL gPanMoved = NO;
static double gLastTapAt = 0;
static BOOL gSingleTapPending = NO;

static CGFloat ballSize(void) {
    return gSizeMode == 0 ? 46 : (gSizeMode == 2 ? 66 : 56);
}
static CGRect screenBounds(void) {
    id screen = M(CLS("UIScreen"), "mainScreen");
    CGRect b = screen ? MRect(screen, "bounds") : rectMake(0, 0, 390, 844);
    if (b.size.width < 10) b = rectMake(0, 0, 390, 844);
    return b;
}
static void ensureBall(void);
static void closePanel(void);
static void showTasks(void);
static void showSettings(void);
static void goHome(void);
static BOOL minimizeVisibleTasks(void);
static void showNonMultitaskNotice(void);
static void enableMultitaskLaunch(void);
static void ballTappedAction(void);
static void cancelPendingSingleTap(void);
static void scheduleFade(void);
static void wakeBall(void) {
    if (!gBall) return;
    MVD(gBall, "setAlpha:", gOpacity);
    if (gHelper && responds(CLS("NSObject"), "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            CLS("NSObject"), S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("fadeBall:"), NULL);
}
static void scheduleFade(void) {
    if (!gFade || !gHelper || gPanelOpen) return;
    wakeBall();
    if (responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("fadeBall:"), NULL, 3.0);
}
static void placeBall(BOOL animated) {
    if (!gBall) return;
    CGRect b = gRootView ? MRect(gRootView, "bounds") : screenBounds();
    if (b.size.width < 10) b = screenBounds();
    CGFloat s = ballSize();
    CGFloat x = gSide == 0 ? 8 : b.size.width - s - 8;
    CGFloat y = gYRatio * b.size.height - s / 2;
    if (y < 44) y = 44;
    if (y > b.size.height - s - 44) y = b.size.height - s - 44;
    id uiView = CLS("UIView");
    if (animated && uiView && responds(uiView, "beginAnimations:context:")) {
        ((void (*)(id, SEL, id, void *))objc_msgSend)(uiView, S("beginAnimations:context:"), NULL, NULL);
        MVD(uiView, "setAnimationDuration:", 0.25);
        MVRect(gBall, "setFrame:", rectMake(x, y, s, s));
        MV(uiView, "commitAnimations");
    } else {
        MVRect(gBall, "setFrame:", rectMake(x, y, s, s));
    }
    // inner ring/dot like AssistiveTouch
    if (gBallInner) {
        CGFloat inset = s * 0.22;
        MVRect(gBallInner, "setFrame:", rectMake(inset, inset, s - inset * 2, s - inset * 2));
        setCorner(gBallInner, (s - inset * 2) / 2);
    }
    setCorner(gBall, s / 2);
}

// ---- go home ----
static id findTabController(id vc, int depth) {
    if (!vc || depth > 6) return NULL;
    if (isKind(vc, "UITabBarController")) return vc;
    id tbc = M(vc, "tabBarController");
    if (tbc) return tbc;
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++) {
        id f = findTabController(MAt(children, i), depth + 1);
        if (f) return f;
    }
    id presented = M(vc, "presentedViewController");
    if (presented && presented != vc) return findTabController(presented, depth + 1);
    return NULL;
}
static BOOL isGuestProcess(void) {
    id defaults = CLS("NSUserDefaults");
    if (!defaults) return NO;
    if (responds(defaults, "guestAppInfo") && M(defaults, "guestAppInfo")) return YES;
    if (responds(defaults, "isLiveProcess") && MB(defaults, "isLiveProcess")) return YES;
    return NO;
}
// The original LCOrbit plugin references exactly these host
// keys (LCLaunchInMultitaskMode / LCMultitaskMode /
// lcSharedDefaults + setBool:/setInteger:) for its fullscreen
// multitask mode. Background-keeping return is only possible
// when the guest was launched as a multitask window: a guest
// launched non-multitask replaced the host UI in-process, so
// switching back to the host necessarily terminates it (the
// "切换到 LiveContainer 将终止当前 App" confirmation). So
// while this ball is installed, keep multitask launch on:
// virtual-window mode (0, the mode whose
// DecoratedAppSceneViewController has minimizeWindow) and
// maximized, so guests still open fullscreen. Written to the
// standard defaults (where LCAppModel reads
// LCLaunchInMultitaskMode) and the app-group shared defaults
// (where LCMultitaskMode lives), via every accessor the host
// exposes. Per-app "multitask specified = no" / classic-mode
// apps still launch non-multitask; single tap then shows a
// notice instead of terminating them (see goHome).
static void enableMultitaskLaunch(void) {
    id defaultsCls = CLS("NSUserDefaults");
    if (!defaultsCls) return;
    const char *accessors[] = {
        "standardUserDefaults", "lcSharedDefaults", "lcUserDefaults",
    };
    for (int i = 0; i < 3; i++) {
        if (!responds(defaultsCls, accessors[i])) continue;
        id store = M(defaultsCls, accessors[i]);
        if (!store) continue;
        if (responds(store, "setBool:forKey:")) {
            ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
                store, S("setBool:forKey:"), YES,
                nsstr("LCLaunchInMultitaskMode"));
            ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
                store, S("setBool:forKey:"), YES,
                nsstr("LCLaunchMultitaskMaximized"));
        }
        if (responds(store, "setInteger:forKey:"))
            ((void (*)(id, SEL, NSInteger, id))objc_msgSend)(
                store, S("setInteger:forKey:"), 0,
                nsstr("LCMultitaskMode"));
        // NOTE: do not touch the built-in module's config
        // here; replacing it is done by disabling it in the
        // module page. Force-hiding/writing its switch from
        // this plugin broke the host multitask chrome.
        MV(store, "synchronize");
    }
}
static BOOL switchToAppTab(void) {
    id app = M(CLS("UIApplication"), "sharedApplication");
    if (!app) return NO;
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id windows = M(MAt(sceneArr, i), "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (!w || MB(w, "isHidden")) continue;
            id root = M(w, "rootViewController");
            id tbc = findTabController(root, 0);
            if (!tbc) continue;
            id presented = M(root, "presentedViewController");
            if (presented && responds(root, "dismissViewControllerAnimated:completion:"))
                ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
                    root, S("dismissViewControllerAnimated:completion:"), YES, NULL);
            id vcs = M(tbc, "viewControllers");
            NSInteger idx = MCount(vcs) > 1 ? 1 : 0;
            for (NSUInteger k = 0; k < MCount(vcs); k++) {
                id title = M(MAt(vcs, k), "title");
                id item = M(MAt(vcs, k), "tabBarItem");
                id itemTitle = item ? M(item, "title") : NULL;
                if ((title && responds(title, "isEqualToString:") &&
                     ((BOOL (*)(id, SEL, id))objc_msgSend)(title, S("isEqualToString:"), nsstr("App"))) ||
                    (itemTitle && responds(itemTitle, "isEqualToString:") &&
                     ((BOOL (*)(id, SEL, id))objc_msgSend)(itemTitle, S("isEqualToString:"), nsstr("App")))) {
                    idx = (NSInteger)k;
                    break;
                }
            }
            MVL(tbc, "setSelectedIndex:", idx);
            if (responds(w, "makeKeyAndVisible")) MV(w, "makeKeyAndVisible");
            return YES;
        }
    }
    return NO;
}
// Single tap = minimize + home, guest keeps running.
// Host process: minimize every visible multitask guest window
// (DecoratedAppSceneViewController minimizeWindow, the same
// entry the host window bar / dock minimize-all / LCOrbit use;
// native-window guests are hidden, not terminated), then show
// the App tab. Guest process: the guest was launched
// non-multitask and replaced the host UI, so there is no way
// to show the host without terminating it -- never open the
// livecontainer-launch?bundle-name=ui URL (that is what popped
// the terminate confirmation); enable multitask launch for
// the next launch and tell the user instead.
static void goHome(void) {
    closePanel();
    enableMultitaskLaunch();
    if (isGuestProcess()) {
        showNonMultitaskNotice();
        return;
    }
    minimizeVisibleTasks();
    switchToAppTab();
    // ball may have been attached to a just-hidden native guest
    // window; re-attach to the host window now and again after
    // the minimize animation.
    ensureBall();
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("installBall:"), NULL, 0.45);
}

// ---- panel UI ----
static id makeLabel(id parent, const char *text, CGFloat x, CGFloat y, CGFloat w, CGFloat h,
                    CGFloat fontSize, BOOL bold, id color) {
    id label = M(CLS("UILabel"), "alloc");
    if (!label) return NULL;
    label = ((id (*)(id, SEL, CGRect))objc_msgSend)(label, S("initWithFrame:"), rectMake(x, y, w, h));
    MV1(label, "setText:", nsstr(text));
    id font = bold
        ? ((id (*)(id, SEL, CGFloat))objc_msgSend)(CLS("UIFont"), S("boldSystemFontOfSize:"), fontSize)
        : ((id (*)(id, SEL, CGFloat))objc_msgSend)(CLS("UIFont"), S("systemFontOfSize:"), fontSize);
    if (font) MV1(label, "setFont:", font);
    if (color) MV1(label, "setTextColor:", color);
    if (parent) MV1(parent, "addSubview:", label);
    return label;
}
static id makeButton(id parent, const char *text, CGFloat x, CGFloat y, CGFloat w, CGFloat h,
                     const char *action, BOOL destructive) {
    id btn = responds(CLS("UIButton"), "buttonWithType:")
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(CLS("UIButton"), S("buttonWithType:"), 1)
        : NULL;
    if (!btn) return NULL;
    MVRect(btn, "setFrame:", rectMake(x, y, w, h));
    if (responds(btn, "setTitle:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(btn, S("setTitle:forState:"), nsstr(text), 0);
    id font = ((id (*)(id, SEL, CGFloat))objc_msgSend)(CLS("UIFont"), S("systemFontOfSize:"), 16);
    id titleLabel = M(btn, "titleLabel");
    if (font && titleLabel) MV1(titleLabel, "setFont:", font);
    id titleColor = destructive ? colorRGBA(1, 0.23, 0.19, 1)
                                : sysColor("labelColor", 0, 0, 0, 1);
    if (titleColor && responds(btn, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitleColor:forState:"), titleColor, 0);
    setBg(btn, sysColor("secondarySystemBackgroundColor", 0.95, 0.95, 0.97, 1));
    setCorner(btn, 12);
    if (gHelper && responds(btn, "addTarget:action:forControlEvents:"))
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper, S(action), 64);
    if (parent) MV1(parent, "addSubview:", btn);
    return btn;
}
static void closePanel(void) {
    gPanelOpen = NO;
    if (gDim) {
        MV(gDim, "removeFromSuperview");
        gDim = NULL;
    }
    if (gPanel) {
        MV(gPanel, "removeFromSuperview");
        gPanel = NULL;
    }
    scheduleFade();
}
static id openPanel(CGFloat height) {
    ensureBall();
    if (!gRootView) return NULL;
    closePanel();
    wakeBall();
    CGRect b = gRootView ? MRect(gRootView, "bounds") : screenBounds();
    if (b.size.width < 10) b = screenBounds();
    if (!gDim) {
        gDim = retain(M(CLS("UIView"), "alloc"));
        if (gDim) gDim = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gDim, S("initWithFrame:"), b));
        setBg(gDim, colorRGBA(0, 0, 0, 0.25));
        id tapCls = CLS("UITapGestureRecognizer");
        if (tapCls && gHelper) {
            id tap = M(tapCls, "alloc");
            tap = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                tap, S("initWithTarget:action:"), gHelper, S("dimTapped:"));
            if (tap) MV1(gDim, "addGestureRecognizer:", tap);
        }
        MV1(gRootView, "addSubview:", gDim);
    }
    MVRect(gDim, "setFrame:", b);
    MVB(gDim, "setHidden:", NO);
    MVB(gDim, "setUserInteractionEnabled:", YES);
    if (responds(gRootView, "bringSubviewToFront:"))
        ((void (*)(id, SEL, id))objc_msgSend)(gRootView, S("bringSubviewToFront:"), gDim);

    CGFloat w = b.size.width - 48;
    if (w > 320) w = 320;
    CGFloat x = (b.size.width - w) / 2;
    CGFloat y = (b.size.height - height) / 2;
    gPanel = retain(M(CLS("UIView"), "alloc"));
    if (!gPanel) return NULL;
    gPanel = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
        gPanel, S("initWithFrame:"), rectMake(x, y, w, height)));
    setBg(gPanel, sysColor("systemBackgroundColor", 1, 1, 1, 1));
    setCorner(gPanel, 20);
    MV1(gRootView, "addSubview:", gPanel);
    if (responds(gRootView, "bringSubviewToFront:"))
        ((void (*)(id, SEL, id))objc_msgSend)(gRootView, S("bringSubviewToFront:"), gPanel);
    // normal hierarchy in the host window: dim below panel, ball below dim.
    // (Old build returned the dim from hitTest for every point
    // while a panel was open, so panel controls never got taps.)
    gPanelOpen = YES;
    return gPanel;
}
static id makeSegmented(id parent, const char *a, const char *b, const char *c,
                        CGFloat x, CGFloat y, CGFloat w, NSInteger selected, NSInteger tag) {
    id items = M(CLS("NSMutableArray"), "array");
    if (!items) return NULL;
    MV1(items, "addObject:", nsstr(a));
    if (b) MV1(items, "addObject:", nsstr(b));
    if (c) MV1(items, "addObject:", nsstr(c));
    id seg = M(CLS("UISegmentedControl"), "alloc");
    if (!seg) return NULL;
    seg = ((id (*)(id, SEL, id))objc_msgSend)(seg, S("initWithItems:"), items);
    MVRect(seg, "setFrame:", rectMake(x, y, w, 32));
    MVL(seg, "setSelectedSegmentIndex:", selected);
    MVL(seg, "setTag:", tag);
    if (gHelper && responds(seg, "addTarget:action:forControlEvents:"))
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            seg, S("addTarget:action:forControlEvents:"), gHelper, S("segChanged:"), 4096);
    if (parent) MV1(parent, "addSubview:", seg);
    return seg;
}
static void showSettings(void) {
    id panel = openPanel(480);
    if (!panel) return;
    CGRect pf = MRect(panel, "frame");
    CGFloat w = pf.size.width;
    id labelColor = sysColor("labelColor", 0, 0, 0, 1);
    id subColor = sysColor("secondaryLabelColor", 0.4, 0.4, 0.45, 1);
    makeLabel(panel, "悬浮球设置", 20, 14, w - 40, 26, 17, YES, labelColor);

    makeLabel(panel, "大小", 20, 56, 80, 24, 15, NO, labelColor);
    makeSegmented(panel, "小", "中", "大", 110, 52, w - 130, gSizeMode, 1);

    makeLabel(panel, "单击", 20, 104, 80, 24, 15, NO, labelColor);
    makeLabel(panel, "最小化返回（后台保留）", 110, 104, w - 130, 24, 15, NO, labelColor);
    makeLabel(panel, "双击", 20, 132, 80, 24, 15, NO, labelColor);
    makeLabel(panel, "后台任务", 110, 132, w - 130, 24, 15, NO, labelColor);

    makeLabel(panel, "透明度", 20, 180, 80, 24, 15, NO, labelColor);
    id slider = M(CLS("UISlider"), "alloc");
    if (slider) {
        slider = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            slider, S("initWithFrame:"), rectMake(110, 176, w - 130, 32));
        if (responds(slider, "setMinimumValue:"))
            ((void (*)(id, SEL, float))objc_msgSend)(slider, S("setMinimumValue:"), 0.3f);
        if (responds(slider, "setMaximumValue:"))
            ((void (*)(id, SEL, float))objc_msgSend)(slider, S("setMaximumValue:"), 1.0f);
        if (responds(slider, "setValue:"))
            ((void (*)(id, SEL, float))objc_msgSend)(slider, S("setValue:"), (float)gOpacity);
        if (gHelper && responds(slider, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                slider, S("addTarget:action:forControlEvents:"), gHelper, S("opacityChanged:"), 4096);
        MV1(panel, "addSubview:", slider);
    }

    makeLabel(panel, "停手自动淡化", 20, 228, 160, 24, 15, NO, labelColor);
    id sw = M(CLS("UISwitch"), "alloc");
    if (sw) {
        sw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            sw, S("initWithFrame:"), rectMake(w - 71, 224, 51, 31));
        MVB(sw, "setOn:", gFade);
        if (gHelper && responds(sw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                sw, S("addTarget:action:forControlEvents:"), gHelper, S("fadeChanged:"), 4096);
        MV1(panel, "addSubview:", sw);
    }

    id hint = makeLabel(panel, "长按悬浮球打开本设置，拖动可贴边。单击最小化后台保留，不终止软件。装本插件前请在模块页禁用自带手势插件，避免两个球。",
                        20, 268, w - 40, 48, 13, NO, subColor);
    if (hint) MVL(hint, "setNumberOfLines:", 0);
    makeButton(panel, "恢复默认位置", 16, 324, w - 32, 48, "resetPosition:", NO);
    makeButton(panel, "隐藏悬浮球（本次）", 16, 380, w - 32, 48, "menuHide:", YES);
    makeButton(panel, "关闭", 16, 432, w - 32, 36, "closePanelBtn:", NO);
}
// Shown instead of terminating: this guest was launched
// non-multitask, so showing the host UI would kill it.
// Multitask launch has been enabled; next launch single tap
// minimizes and keeps it running.
static void showNonMultitaskNotice(void) {
    id panel = openPanel(264);
    if (!panel) return;
    CGRect pf = MRect(panel, "frame");
    CGFloat w = pf.size.width;
    id labelColor = sysColor("labelColor", 0, 0, 0, 1);
    id subColor = sysColor("secondaryLabelColor", 0.4, 0.4, 0.45, 1);
    makeLabel(panel, "无法后台返回", 20, 14, w - 40, 26, 17, YES, labelColor);
    id body = makeLabel(panel,
        "当前软件不是多任务启动，返回主页会终止它，所以没有返回。已自动开启多任务启动：下次打开软件后，单击悬浮球即可最小化返回，软件后台保留不终止。",
        20, 48, w - 40, 132, 14, NO, subColor);
    if (body) MVL(body, "setNumberOfLines:", 0);
    makeButton(panel, "知道了", 16, 196, w - 32, 48, "closePanelBtn:", NO);
}


// ---- background tasks ----
// Running multitask apps live in the host process as
// DecoratedAppSceneViewController (virtual windows, closeWindow)
// or standalone AppSceneViewController (native windows,
// terminate). Enumerate them from the window / VC hierarchy at
// double-tap time only; no polling, no manager instantiation.
#define MAX_TASKS 32
static id gTaskVCs[MAX_TASKS];
static NSInteger gTaskCount = 0;

static BOOL classNameContains(id o, const char *sub) {
    if (!o) return NO;
    const char *n = class_getName(object_getClass(o));
    return n && strstr(n, sub) != NULL;
}
static id taskSceneVC(id vc) {
    return vc && responds(vc, "appSceneVC") ? M(vc, "appSceneVC") : NULL;
}
static BOOL taskIsRunning(id vc) {
    id scene = taskSceneVC(vc);
    if (!scene && classNameContains(vc, "AppSceneViewController")) scene = vc;
    if (scene && responds(scene, "isAppRunning")) return MB(scene, "isAppRunning");
    return YES;
}
static void addTaskVC(id vc) {
    if (!vc || gTaskCount >= MAX_TASKS) return;
    if (classNameContains(vc, "LCSimpleBall")) return;
    BOOL decorated = classNameContains(vc, "DecoratedAppSceneViewController") ||
                     (responds(vc, "closeWindow") && taskSceneVC(vc));
    BOOL sceneOnly = classNameContains(vc, "AppSceneViewController");
    if (!decorated && !sceneOnly) return;
    if (!taskIsRunning(vc)) return;
    id myScene = taskSceneVC(vc);
    for (NSInteger i = 0; i < gTaskCount; i++) {
        if (gTaskVCs[i] == vc) return;
        id otherScene = taskSceneVC(gTaskVCs[i]);
        // a decorated window and its child scene VC are one task
        if (myScene && otherScene == myScene) return;
        if (sceneOnly && otherScene == vc) return;
        if (decorated && myScene && gTaskVCs[i] == myScene) {
            gTaskVCs[i] = vc; // prefer the decorated wrapper
            return;
        }
    }
    gTaskVCs[gTaskCount++] = vc;
}
static void collectTasksInView(id view, int depth) {
    if (!view || depth > 24) return;
    if (responds(view, "_viewDelegate")) addTaskVC(M(view, "_viewDelegate"));
    id subs = M(view, "subviews");
    for (NSUInteger i = 0; i < MCount(subs); i++)
        collectTasksInView(MAt(subs, i), depth + 1);
}
static void collectTasksInVC(id vc, int depth) {
    if (!vc || depth > 16) return;
    addTaskVC(vc);
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++)
        collectTasksInVC(MAt(children, i), depth + 1);
    id presented = M(vc, "presentedViewController");
    if (presented && presented != vc) collectTasksInVC(presented, depth + 1);
    id nav = M(vc, "navigationController");
    if (nav && nav != vc) {
        id stack = M(nav, "viewControllers");
        for (NSUInteger i = 0; i < MCount(stack); i++)
            collectTasksInVC(MAt(stack, i), depth + 1);
    }
}
static void collectTasks(void) {
    gTaskCount = 0;
    for (int i = 0; i < MAX_TASKS; i++) gTaskVCs[i] = NULL;
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id windows = M(MAt(sceneArr, i), "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (!w) continue;
            collectTasksInView(w, 0);
            collectTasksInVC(M(w, "rootViewController"), 0);
        }
    }
    if (gTaskCount == 0) {
        id windows = M(app, "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (!w) continue;
            collectTasksInView(w, 0);
            collectTasksInVC(M(w, "rootViewController"), 0);
        }
    }
}
static id taskDisplayName(id vc) {
    id title = M(vc, "title");
    if (title && MCount(title) > 0) return title;
    id scene = taskSceneVC(vc);
    if (!scene && classNameContains(vc, "AppSceneViewController")) scene = vc;
    id bundleId = scene && responds(scene, "bundleId") ? M(scene, "bundleId") : NULL;
    if (bundleId && MCount(bundleId) > 0) return bundleId;
    return nsstr("应用");
}
static void closeTaskVC(id vc) {
    if (!vc) return;
    if (responds(vc, "closeWindow")) { MV(vc, "closeWindow"); return; }
    id scene = taskSceneVC(vc);
    if (scene && responds(scene, "terminate")) { MV(scene, "terminate"); return; }
    if (responds(vc, "terminate")) MV(vc, "terminate");
}
static void bringTaskToFront(id vc) {
    closePanel();
    id view = M(vc, "view");
    if (!view) return;
    MVB(view, "setHidden:", NO);
    MVD(view, "setAlpha:", 1);
    id superview = M(view, "superview");
    if (superview && responds(superview, "bringSubviewToFront:"))
        ((void (*)(id, SEL, id))objc_msgSend)(superview, S("bringSubviewToFront:"), view);
    id window = M(view, "window");
    if (window) {
        MVB(window, "setHidden:", NO);
        if (responds(window, "makeKeyAndVisible")) MV(window, "makeKeyAndVisible");
    }
    if (responds(vc, "unminimizeWindow")) MV(vc, "unminimizeWindow");
}
// Minimize every visible guest window, keep all of them
// running. Virtual-window guests go through the host's own
// minimizeWindow (window-bar minus button / dock
// minimize-all / LCOrbit entry): it only hides the decorated
// view, the guest process and scene stay alive, and
// bringTaskToFront / the dock restores it. Native-window
// guests have no minimizeWindow, so hide their view (and
// their scene window, unless it is the host tab window);
// bringTaskToFront unhides both. Never closeWindow/terminate.
static BOOL minimizeVisibleTasks(void) {
    collectTasks();
    BOOL did = NO;
    for (NSInteger i = 0; i < gTaskCount; i++) {
        id vc = gTaskVCs[i];
        id view = M(vc, "view");
        if (!view || MB(view, "isHidden")) continue;
        double alpha = responds(view, "alpha")
            ? ((double (*)(id, SEL))objc_msgSend)(view, S("alpha")) : 1;
        if (alpha < 0.1) continue;
        id window = M(view, "window");
        if (window && MB(window, "isHidden")) continue;
        if (responds(vc, "minimizeWindow")) {
            MV(vc, "minimizeWindow");
            did = YES;
            continue;
        }
        MVB(view, "setHidden:", YES);
        if (window && !findTabController(M(window, "rootViewController"), 0))
            MVB(window, "setHidden:", YES);
        did = YES;
    }
    return did;
}
static void showKillAllConfirm(void) {
    id panel = openPanel(232);
    if (!panel) return;
    CGRect pf = MRect(panel, "frame");
    CGFloat w = pf.size.width;
    id labelColor = sysColor("labelColor", 0, 0, 0, 1);
    id subColor = sysColor("secondaryLabelColor", 0.4, 0.4, 0.45, 1);
    makeLabel(panel, "退出全部软件", 20, 14, w - 40, 26, 17, YES, labelColor);
    makeLabel(panel, "后台运行的软件将全部退出，未保存的数据可能丢失。",
              20, 48, w - 40, 44, 13, NO, subColor);
    makeButton(panel, "确认退出全部", 16, 108, w - 32, 48, "killAllConfirm:", YES);
    makeButton(panel, "取消", 16, 164, w - 32, 48, "tasksBack:", NO);
}
static void showTasks(void) {
    collectTasks();
    CGRect b = screenBounds();
    NSInteger rows = gTaskCount;
    CGFloat listH = rows > 0 ? rows * 56 : 44;
    if (listH > 336) listH = 336;
    CGFloat height = 92 + listH + 56 + 48 + 16;
    if (height > b.size.height - 80) height = b.size.height - 80;
    id panel = openPanel(height);
    if (!panel) return;
    CGRect pf = MRect(panel, "frame");
    CGFloat w = pf.size.width;
    id labelColor = sysColor("labelColor", 0, 0, 0, 1);
    id subColor = sysColor("secondaryLabelColor", 0.4, 0.4, 0.45, 1);
    makeLabel(panel, "后台任务", 20, 14, w - 40, 26, 17, YES, labelColor);
    if (isGuestProcess() && rows == 0) {
        makeLabel(panel, "当前软件不是多任务启动。已开启多任务启动，下次打开后双击可查看后台任务。",
                  20, 48, w - 40, 40, 13, NO, subColor);
    } else if (rows == 0) {
        makeLabel(panel, "没有正在运行的软件", 20, 48, w - 40, 24, 14, NO, subColor);
    } else {
        // build the count text without NSNumber boxing games
        char buf[64];
        int n = (int)rows;
        const char *pre = "正在运行 ";
        int pos = 0;
        while (pre[pos] && pos < 40) { buf[pos] = pre[pos]; pos++; }
        if (n >= 10) buf[pos++] = (char)('0' + n / 10);
        buf[pos++] = (char)('0' + n % 10);
        const char *post = " 个软件";
        for (int i = 0; post[i] && pos < 60; i++) buf[pos++] = post[i];
        buf[pos] = 0;
        makeLabel(panel, buf, 20, 44, w - 40, 22, 13, NO, subColor);
    }

    CGFloat listY = 76;
    CGFloat listAvail = height - listY - 56 - 48 - 16;
    if (listAvail < 44) listAvail = 44;
    id scroll = M(CLS("UIScrollView"), "alloc");
    if (scroll) {
        scroll = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            scroll, S("initWithFrame:"), rectMake(0, listY, w, listAvail));
        MVB(scroll, "setShowsVerticalScrollIndicator:", NO);
        if (responds(scroll, "setContentSize:"))
            ((void (*)(id, SEL, CGSize))objc_msgSend)(
                scroll, S("setContentSize:"), (CGSize){w, rows > 0 ? rows * 56 : 44});
        MV1(panel, "addSubview:", scroll);
        for (NSInteger i = 0; i < rows; i++) {
            CGFloat y = i * 56 + 4;
            id nameBtn = makeButton(scroll, "", 16, y, w - 32 - 76, 48, "taskSwitch:", NO);
            if (nameBtn) {
                MVL(nameBtn, "setTag:", i);
                if (responds(nameBtn, "setTitle:forState:"))
                    ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                        nameBtn, S("setTitle:forState:"), taskDisplayName(gTaskVCs[i]), 0);
                id tl = M(nameBtn, "titleLabel");
                if (tl) {
                    MVL(tl, "setLineBreakMode:", 4); // truncating tail
                    MVL(tl, "setTextAlignment:", 0); // left
                }
                if (responds(nameBtn, "setContentHorizontalAlignment:"))
                    MVL(nameBtn, "setContentHorizontalAlignment:", 1); // left
            }
            id closeBtn = makeButton(scroll, "退出", w - 32 - 68, y, 68, 48, "taskClose:", YES);
            if (closeBtn) MVL(closeBtn, "setTag:", i);
        }
    }

    CGFloat bottomY = height - 56 - 48 - 8;
    if (rows > 0)
        makeButton(panel, "一键退出全部软件", 16, bottomY, w - 32, 48, "killAllTasks:", YES);
    makeButton(panel, "关闭", 16, height - 56, w - 32, 44, "closePanelBtn:", NO);
}

// ---- foreground scene (reference: FMManager foregroundScene) ----
// First UIWindowScene whose activationState == 0
// (foregroundActive); nil otherwise. No scoring/fallback:
// binding to a background guest scene is what made the ball
// invisible or untappable in earlier builds.
static id foregroundScene(void) {
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        if (responds(scene, "activationState") &&
            ML(scene, "activationState") == 0)
            return scene;
    }
    return NULL;
}

// ---- pass-through container (LCOrbitPassThroughView) ----
// hitTest: super result, but nil when the hit is the
// container itself, so touches outside ball/panel fall
// through the overlay window to the page below. The window
// itself needs no hitTest override (the reference window
// hitTest only posts a screen-touched notification and
// returns the super result).
static id passThroughHitTest(id self, SEL cmd, CGPoint point, id event) {
    ObjCSuper sup = { self, class_getSuperclass(object_getClass(self)) };
    id hit = ((id (*)(ObjCSuper *, SEL, CGPoint, id))msgSendSuperFn())(
        &sup, cmd, point, event);
    return hit == self ? NULL : hit;
}

// ---- orb button (FMHitButton) ----
// touches only record timestamps and call super; tap/drag/
// long-press are UIControl target-action + gesture
// recognizers, exactly like the reference drawOrb.
static double gTouchBeganAt = 0;
static double gTouchEndedAt = 0;
static BOOL ballPointInside(id self, SEL cmd, CGPoint point, id event) {
    (void)cmd; (void)event;
    // reference: hit width/height at least 44, height is
    // bounds height + 20, anchored to the docked edge
    CGRect b = MRect(self, "bounds");
    CGFloat w = b.size.width > 44 ? b.size.width : 44;
    CGFloat h = b.size.height + 20 > 44 ? b.size.height + 20 : 44;
    CGFloat x = gSide == 0 ? 0 : b.size.width - w;
    CGFloat y = (b.size.height - h) / 2;
    return point.x >= x && point.x <= x + w &&
           point.y >= y && point.y <= y + h;
}
static void ballTouchesBegan(id self, SEL cmd, id touches, id event) {
    id touch = touches && responds(touches, "anyObject")
        ? M(touches, "anyObject") : NULL;
    if (touch && responds(touch, "timestamp"))
        gTouchBeganAt = ((double (*)(id, SEL))objc_msgSend)(touch, S("timestamp"));
    ObjCSuper sup = { self, class_getSuperclass(object_getClass(self)) };
    ((void (*)(ObjCSuper *, SEL, id, id))msgSendSuperFn())(&sup, cmd, touches, event);
}
static void ballTouchesEnded(id self, SEL cmd, id touches, id event) {
    id touch = touches && responds(touches, "anyObject")
        ? M(touches, "anyObject") : NULL;
    if (touch && responds(touch, "timestamp"))
        gTouchEndedAt = ((double (*)(id, SEL))objc_msgSend)(touch, S("timestamp"));
    ObjCSuper sup = { self, class_getSuperclass(object_getClass(self)) };
    ((void (*)(ObjCSuper *, SEL, id, id))msgSendSuperFn())(&sup, cmd, touches, event);
}
static void ballTouchesCancelled(id self, SEL cmd, id touches, id event) {
    ObjCSuper sup = { self, class_getSuperclass(object_getClass(self)) };
    ((void (*)(ObjCSuper *, SEL, id, id))msgSendSuperFn())(&sup, cmd, touches, event);
}

static Class registerSubclass(const char *name, const char *superName) {
    Class cls = objc_getClass(name);
    if (cls) return cls;
    Class superCls = objc_getClass(superName);
    if (!superCls) return NULL;
    return objc_allocateClassPair(superCls, name, 0);
}

// ---- mount (LCOrbitOverlayManager mountModule:inScene:) ----
static void ensureBall(void) {
    loadPrefs();
    if (gPanelOpen && !gPanel) gPanelOpen = NO; // never stuck
    if (isGuestProcess()) return; // reference: no core in guest
    id scene = foregroundScene();
    if (!scene) return; // retry on scene-activate notification
    id coord = M(scene, "coordinateSpace");
    CGRect bounds = coord ? MRect(coord, "bounds") : screenBounds();
    if (bounds.size.width < 10 || bounds.size.height < 10) return;

    if (gWindow && gWindowScene != scene) {
        // clearScene + remount in the new scene, like the
        // reference detachFromScene/mountModule:inScene:
        closePanel();
        if (gBall) MV(gBall, "removeFromSuperview");
        MVB(gWindow, "setHidden:", YES);
        MV(gWindow, "release"); gWindow = NULL;
        if (gRootView) { MV(gRootView, "release"); gRootView = NULL; }
        if (gWindowScene) { MV(gWindowScene, "release"); gWindowScene = NULL; }
    }

    if (!gWindow) {
        Class winCls = registerSubclass("LCSimpleBallWindow", "UIWindow");
        if (!winCls) return;
        if (!objc_getClass("LCSimpleBallWindow"))
            objc_registerClassPair(winCls);
        id win = M((id)winCls, "alloc");
        if (!win) return;
        win = responds(win, "initWithWindowScene:")
            ? ((id (*)(id, SEL, id))objc_msgSend)(win, S("initWithWindowScene:"), scene)
            : ((id (*)(id, SEL, CGRect))objc_msgSend)(win, S("initWithFrame:"), bounds);
        if (!win) return;
        gWindow = retain(win);
        gWindowScene = retain(scene);
        MVRect(gWindow, "setFrame:", bounds);
        setBg(gWindow, colorRGBA(0, 0, 0, 0));
        // UIWindowLevelNormal + 75, exactly as the reference
        MVD(gWindow, "setWindowLevel:", 75);

        id vc = M(CLS("UIViewController"), "alloc");
        vc = vc ? ((id (*)(id, SEL))objc_msgSend)(vc, S("init")) : NULL;
        if (!vc) return;
        setBg(M(vc, "view"), colorRGBA(0, 0, 0, 0));
        MV1(gWindow, "setRootViewController:", vc);

        Class contCls = registerSubclass("LCSimpleBallPassThroughView", "UIView");
        if (!contCls) return;
        if (!objc_getClass("LCSimpleBallPassThroughView")) {
            class_addMethod(contCls, S("hitTest:withEvent:"),
                            (IMP)passThroughHitTest,
                            "@40@0:8{CGPoint=dd}16@32");
            objc_registerClassPair(contCls);
        }
        id rootView = M(vc, "view");
        CGRect rb = MRect(rootView, "bounds");
        if (rb.size.width < 10) rb = bounds;
        id container = M((id)contCls, "alloc");
        if (!container) return;
        container = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            container, S("initWithFrame:"), rb);
        if (!container) return;
        gRootView = retain(container);
        setBg(gRootView, colorRGBA(0, 0, 0, 0));
        MVL(gRootView, "setAutoresizingMask:", 18); // flexible W|H
        MV1(rootView, "addSubview:", gRootView);
    } else {
        CGRect wf = MRect(gWindow, "frame");
        if (wf.size.width != bounds.size.width ||
            wf.size.height != bounds.size.height) {
            MVRect(gWindow, "setFrame:", bounds);
            if (!gPanelOpen) placeBall(NO);
        }
    }

    // --- the orb itself (FMManager drawOrb) ---
    if (!gBall) {
        Class ballCls = registerSubclass("LCSimpleBallButton", "UIButton");
        if (!ballCls) return;
        if (!objc_getClass("LCSimpleBallButton")) {
            class_addMethod(ballCls, S("pointInside:withEvent:"),
                            (IMP)ballPointInside,
                            "B40@0:8{CGPoint=dd}16@32");
            class_addMethod(ballCls, S("touchesBegan:withEvent:"),
                            (IMP)ballTouchesBegan, "v32@0:8@16@24");
            class_addMethod(ballCls, S("touchesEnded:withEvent:"),
                            (IMP)ballTouchesEnded, "v32@0:8@16@24");
            class_addMethod(ballCls, S("touchesCancelled:withEvent:"),
                            (IMP)ballTouchesCancelled, "v32@0:8@16@24");
            objc_registerClassPair(ballCls);
        }
        // [FMHitButton buttonWithType:0], tag, setDocksLeft:
        gBall = responds((id)ballCls, "buttonWithType:")
            ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                  (id)ballCls, S("buttonWithType:"), 0)
            : NULL;
        if (!gBall) return;
        gBall = retain(gBall);
        MVL(gBall, "setTag:", 0x23f0);
        MVB(gBall, "setDocksLeft:", gSide == 0);
        MVRect(gBall, "setFrame:",
               rectMake(0, 0, ballSize(), ballSize()));
        setBg(gBall, colorRGBA(0.35, 0.35, 0.38, 0.55));
        id layer = M(gBall, "layer");
        if (layer) {
            MVD(layer, "setBorderWidth:", 1);
            id border = colorRGBA(1, 1, 1, 0.65);
            if (border && responds(layer, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(
                    layer, S("setBorderColor:"), M(border, "CGColor"));
        }
        gBallInner = retain(M(CLS("UIView"), "alloc"));
        if (gBallInner) {
            gBallInner = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                gBallInner, S("initWithFrame:"), rectMake(12, 12, 32, 32)));
            setBg(gBallInner, colorRGBA(1, 1, 1, 0.92));
            MVB(gBallInner, "setUserInteractionEnabled:", NO);
            MV1(gBall, "addSubview:", gBallInner);
        }
        // addTarget: wakeOrb for touchDown (1),
        // tap action for touchUpInside (64)
        if (gHelper && responds(gBall, "addTarget:action:forControlEvents:")) {
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                gBall, S("addTarget:action:forControlEvents:"),
                gHelper, S("ballWake:"), 1);
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                gBall, S("addTarget:action:forControlEvents:"),
                gHelper, S("ballButtonTapped:"), 64);
        }
        // UIPanGestureRecognizer: delaysBegan/Ended NO,
        // cancelsTouchesInView YES (reference drawOrb)
        id panCls = CLS("UIPanGestureRecognizer");
        if (panCls && gHelper) {
            id pan = M(panCls, "alloc");
            pan = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                pan, S("initWithTarget:action:"), gHelper, S("ballPanned:"));
            if (pan) {
                MVB(pan, "setDelaysTouchesBegan:", NO);
                MVB(pan, "setDelaysTouchesEnded:", NO);
                MVB(pan, "setCancelsTouchesInView:", YES);
                MV1(gBall, "addGestureRecognizer:", pan);
            }
        }
        // long-press = settings (reference uses a hold-watch
        // timer off the touch timestamps; a recognizer with
        // the same 0.45s threshold is equivalent here)
        id lpCls = CLS("UILongPressGestureRecognizer");
        if (lpCls && gHelper) {
            id lp = M(lpCls, "alloc");
            lp = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                lp, S("initWithTarget:action:"), gHelper, S("ballLongPressed:"));
            if (lp) {
                MVD(lp, "setMinimumPressDuration:", 0.45);
                MVB(lp, "setCancelsTouchesInView:", YES);
                MV1(gBall, "addGestureRecognizer:", lp);
            }
        }
        MVB(gBall, "setUserInteractionEnabled:", YES);
        MVD(gBall, "setAlpha:", gOpacity);
        MV1(gRootView, "addSubview:", gBall);
        placeBall(NO);
        scheduleFade();
    }
    if (M(gBall, "superview") != gRootView) {
        MV(gBall, "removeFromSuperview");
        MV1(gRootView, "addSubview:", gBall);
        placeBall(NO);
    }
    MVB(gBall, "setDocksLeft:", gSide == 0);
    MVB(gBall, "setHidden:", gHiddenSession);
    MVB(gBall, "setUserInteractionEnabled:", YES);
    if (!gPanelOpen && responds(gRootView, "bringSubviewToFront:"))
        ((void (*)(id, SEL, id))objc_msgSend)(
            gRootView, S("bringSubviewToFront:"), gBall);
    // shown with setHidden:NO only, never makeKeyAndVisible
    MVB(gWindow, "setHidden:", NO);
}

// ---- helper actions ----
static void helperFade(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (gBall && gFade && !gPanelOpen) {
        CGFloat a = gOpacity * 0.6;
        if (a < 0.5) a = 0.5;
        MVD(gBall, "setAlpha:", a);
    }
}
static void cancelPendingSingleTap(void) {
    gSingleTapPending = NO;
    if (gHelper && responds(CLS("NSObject"),
            "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            CLS("NSObject"),
            S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("ballSingleTapFire:"), NULL);
}
static void helperBallSingleTapFire(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gSingleTapPending) return;
    gSingleTapPending = NO;
    if (nowSeconds() < gSuppressTapUntil) return;
    wakeBall();
    goHome(); // single tap = minimize + home, keep running
}
// Manual single/double split on the button's touchUpInside:
// first tap arms a 0.35s timer, a second tap inside the window
// cancels it and opens background tasks instead.
static void ballTappedAction(void) {
    double now = nowSeconds();
    if (now < gSuppressTapUntil) return;
    wakeBall();
    if (gSingleTapPending && now - gLastTapAt < 0.45) {
        cancelPendingSingleTap();
        gLastTapAt = 0;
        gSuppressTapUntil = now + 0.4;
        showTasks(); // double tap = background tasks
        return;
    }
    gLastTapAt = now;
    gSingleTapPending = YES;
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("ballSingleTapFire:"), NULL, 0.35);
    else
        helperBallSingleTapFire(NULL, NULL, NULL);
}
static void helperBallWake(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    wakeBall();
}
static void helperBallButtonTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    ballTappedAction();
}
static void helperTaskSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger i = ML(sender, "tag");
    if (i < 0 || i >= gTaskCount) return;
    bringTaskToFront(gTaskVCs[i]);
}
static void helperRefreshTasks(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    showTasks();
}
static void scheduleTasksRefresh(void) {
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("refreshTasks:"), NULL, 0.6);
}
static void helperTaskClose(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger i = ML(sender, "tag");
    if (i < 0 || i >= gTaskCount) return;
    closeTaskVC(gTaskVCs[i]);
    scheduleTasksRefresh();
}
static void helperKillAllTasks(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gTaskCount == 0) return;
    showKillAllConfirm();
}
static void helperKillAllConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id vcs[MAX_TASKS];
    NSInteger n = gTaskCount;
    for (NSInteger i = 0; i < n; i++) vcs[i] = gTaskVCs[i];
    for (NSInteger i = 0; i < n; i++) closeTaskVC(vcs[i]);
    scheduleTasksRefresh();
}
static void helperTasksBack(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showTasks();
}
static void helperBallLongPressed(id self, SEL cmd, id gesture) {
    (void)self; (void)cmd;
    if (ML(gesture, "state") != 1) return; // began only
    cancelPendingSingleTap();
    gSuppressTapUntil = nowSeconds() + 0.8;
    wakeBall();
    showSettings();
}
static void helperBallPanned(id self, SEL cmd, id gesture) {
    (void)self; (void)cmd;
    if (!gBall || !gRootView) return;
    NSInteger state = ML(gesture, "state");
    CGPoint t = {0, 0};
    if (responds(gesture, "translationInView:"))
        t = ((CGPoint (*)(id, SEL, id))objc_msgSend)(gesture, S("translationInView:"), gRootView);
    if (state == 1) { gPanMoved = NO; wakeBall(); closePanel(); }
    if (state == 2) {
        CGRect f = MRect(gBall, "frame");
        CGFloat nx = f.origin.x + t.x;
        CGFloat ny = f.origin.y + t.y;
        CGRect b = gRootView ? MRect(gRootView, "bounds") : screenBounds();
        if (nx < 0) nx = 0;
        if (ny < 20) ny = 20;
        if (nx > b.size.width - f.size.width) nx = b.size.width - f.size.width;
        if (ny > b.size.height - f.size.height - 20) ny = b.size.height - f.size.height - 20;
        if (t.x > 3 || t.x < -3 || t.y > 3 || t.y < -3) {
            gPanMoved = YES;
            cancelPendingSingleTap();
        }
        MVRect(gBall, "setFrame:", rectMake(nx, ny, f.size.width, f.size.height));
        if (responds(gesture, "setTranslation:inView:"))
            ((void (*)(id, SEL, CGPoint, id))objc_msgSend)(
                gesture, S("setTranslation:inView:"), (CGPoint){0, 0}, gRootView);
    }
    if (state == 3 || state == 4) {
        if (gPanMoved) gSuppressTapUntil = nowSeconds() + 0.4;
        CGRect f = MRect(gBall, "frame");
        CGRect b = gRootView ? MRect(gRootView, "bounds") : screenBounds();
        gSide = (f.origin.x + f.size.width / 2 < b.size.width / 2) ? 0 : 1;
        gYRatio = (f.origin.y + f.size.height / 2) / b.size.height;
        savePrefs();
        placeBall(YES);
        scheduleFade();
    }
}
static void helperMenuHome(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    goHome();
}
static void helperMenuSettings(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showSettings();
}
static void helperMenuHide(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    closePanel();
    gHiddenSession = YES;
    if (gBall) MVB(gBall, "setHidden:", YES);
}
static void helperClosePanelBtn(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    closePanel();
}
static void helperDimTapped(id self, SEL cmd, id gesture) {
    (void)self; (void)cmd; (void)gesture;
    closePanel();
}
static void helperSegChanged(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger tag = ML(sender, "tag");
    NSInteger idx = ML(sender, "selectedSegmentIndex");
    if (tag == 1) { gSizeMode = idx; placeBall(NO); }
    if (tag == 2) gTapAction = idx;
    savePrefs();
}
static void helperOpacityChanged(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (responds(sender, "value"))
        gOpacity = ((float (*)(id, SEL))objc_msgSend)(sender, S("value"));
    wakeBall();
    savePrefs();
}
static void helperFadeChanged(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gFade = MB(sender, "isOn");
    savePrefs();
    if (gFade) scheduleFade(); else wakeBall();
}
static void helperResetPosition(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    gSide = 1;
    gYRatio = 0.45;
    savePrefs();
    placeBall(YES);
}
static void helperAppActive(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    ensureBall();
    if (!gPanelOpen) placeBall(NO);
}
static void helperInstall(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    ensureBall();
}
static void installCallback(void *ctx) {
    (void)ctx;
    if (gInstalled) { ensureBall(); return; }
    gInstalled = YES;
    // reference constructor: live (guest) process installs
    // only the audio guard; the core/ball starts in the
    // host process, where multitask guests are windows.
    if (isGuestProcess()) return;
    loadPrefs();
    // guests must launch as multitask windows for single-tap
    // minimize/background-keep to be possible at all
    enableMultitaskLaunch();
    Class helperCls = objc_getClass("LCSimpleBallHelper");
    if (!helperCls) {
        helperCls = objc_allocateClassPair(objc_getClass("NSObject"), "LCSimpleBallHelper", 0);
        if (!helperCls) return;
        class_addMethod(helperCls, S("fadeBall:"), (IMP)helperFade, "v@:@");
        class_addMethod(helperCls, S("ballWake:"), (IMP)helperBallWake, "v@:@");
        class_addMethod(helperCls, S("ballButtonTapped:"), (IMP)helperBallButtonTapped, "v@:@");
        class_addMethod(helperCls, S("ballSingleTapFire:"), (IMP)helperBallSingleTapFire, "v@:@");
        class_addMethod(helperCls, S("taskSwitch:"), (IMP)helperTaskSwitch, "v@:@");
        class_addMethod(helperCls, S("taskClose:"), (IMP)helperTaskClose, "v@:@");
        class_addMethod(helperCls, S("killAllTasks:"), (IMP)helperKillAllTasks, "v@:@");
        class_addMethod(helperCls, S("killAllConfirm:"), (IMP)helperKillAllConfirm, "v@:@");
        class_addMethod(helperCls, S("tasksBack:"), (IMP)helperTasksBack, "v@:@");
        class_addMethod(helperCls, S("refreshTasks:"), (IMP)helperRefreshTasks, "v@:@");
        class_addMethod(helperCls, S("ballLongPressed:"), (IMP)helperBallLongPressed, "v@:@");
        class_addMethod(helperCls, S("ballPanned:"), (IMP)helperBallPanned, "v@:@");
        class_addMethod(helperCls, S("menuHome:"), (IMP)helperMenuHome, "v@:@");
        class_addMethod(helperCls, S("menuSettings:"), (IMP)helperMenuSettings, "v@:@");
        class_addMethod(helperCls, S("menuHide:"), (IMP)helperMenuHide, "v@:@");
        class_addMethod(helperCls, S("closePanelBtn:"), (IMP)helperClosePanelBtn, "v@:@");
        class_addMethod(helperCls, S("dimTapped:"), (IMP)helperDimTapped, "v@:@");
        class_addMethod(helperCls, S("segChanged:"), (IMP)helperSegChanged, "v@:@");
        class_addMethod(helperCls, S("opacityChanged:"), (IMP)helperOpacityChanged, "v@:@");
        class_addMethod(helperCls, S("fadeChanged:"), (IMP)helperFadeChanged, "v@:@");
        class_addMethod(helperCls, S("resetPosition:"), (IMP)helperResetPosition, "v@:@");
        class_addMethod(helperCls, S("appActive:"), (IMP)helperAppActive, "v@:@");
        class_addMethod(helperCls, S("installBall:"), (IMP)helperInstall, "v@:@");
        objc_registerClassPair(helperCls);
    }
    gHelper = retain(M((id)helperCls, "alloc"));
    if (gHelper) gHelper = retain(((id (*)(id, SEL))objc_msgSend)(gHelper, S("init")));

    // No viewDidAppear swizzle: the reference mounts per
    // scene and follows scene/window notifications. A global
    // swizzle intervened in every guest launch layout.
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (center && gHelper && responds(center, "addObserver:selector:name:object:")) {
        // LCOrbitCore start registers these lifecycle names
        // (plus orientation) and re-notifies modules on each
        const char *names[] = {
            "UIApplicationDidBecomeActiveNotification",
            "UIApplicationWillEnterForegroundNotification",
            "UIApplicationDidEnterBackgroundNotification",
            "UIApplicationWillResignActiveNotification",
            "UISceneDidActivateNotification",
            "UISceneWillEnterForegroundNotification",
            "UISceneWillDeactivateNotification",
            "UISceneDidDisconnectNotification",
            "UIApplicationDidReceiveMemoryWarningNotification",
            "UIWindowDidBecomeVisibleNotification",
            "UIApplicationDidChangeStatusBarOrientationNotification",
            "UIDeviceOrientationDidChangeNotification",
        };
        for (int i = 0; i < 12; i++)
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("appActive:"), nsstr(names[i]), NULL);
    }
    ensureBall();
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        double delays[] = {0.7, 2.5};
        for (int i = 0; i < 2; i++)
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("installBall:"), NULL, delays[i]);
    }
}

__attribute__((constructor)) static void lcSimpleBallInit(void) {
    dispatch_async_f(&_dispatch_main_q, NULL, installCallback);
}
