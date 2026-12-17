// LCSimpleGrid.c v11.18 — cold-start black flash: first frame is
// the wallpaper average color (exact, cached in custom.plist) so
// cold start enters straight into the wallpaper tone, then the
// wallpaper image itself; no wallpaper -> system light color.
// Never the old 0.13 dark-mode placeholder, never dark
// systemBackground. Host view + window backgrounds painted the
// same color, constructor covers synchronously when the host
// view already exists, wallpaper decoded before first cover,
// card scan stays async so it never blocks the first frame.
// v11.17 — settings layout scheme: two / three /
// four per row (native-one removed; turning the grid off is
// native). Old persisted native-one value maps to two-per-row.
// Mode values kept stable: 0=two, 1=four, 3=three (2 was native).
// v11.15 — geometry rollback to v11.7: page scroll
// views are full-screen again (no v11.11 coexist clipping between
// header and indicator, no v11.13/14 gradient/hard-clip), first
// row starts below the transparent header via content top pad,
// bottom content reserve clears the indicator/tab bar. Unlimited
// screens, fixed home, launch path and v11.12 zero-interference
// kept. (Right-edge blue pill is another plugin's handle.)
// v11.13 — transparent gradient header, entry scroll reset.
// v11.12 — zero interference while a guest runs
// (foreground or background multitask): hooks only react to the
// host App page, refresh is gated off while a guest window is
// foreground, no periodic coexist scan / z-order fighting in layout.
// v11.11 — coexist with multitask dock / running
// indicator: clipped scroll area, frosted header, dynamic reserves.
// Launch path untouched (v11.10).
// v11.9 guest-hide/gesture changes broke app launching; reverted.
// v11.9 — guest enter/exit recovery.
// v11.8 — unlimited apps per screen: main/sub screens
// are user-assigned only (drag), each page scrolls vertically without
// a row limit; assignment persisted as __pages__ in custom.plist.
// v11.7 — house-dot indicator, fixed row gap, rotation relayout.
// v11.3 — four-per-row, drag reorder across pages.
// v12 — iOS home-screen paging (4 cols, page dots).
// v11 — centered App title + original add-app button.
// v10 — edit-mode switch gates long-press rename/icon.
// v8 — full-screen opaque overlay with own header +
// stronger dynamic card colors. v7 — single settings entry.
// v5 — pure C + ObjC runtime, LiveContainer host grid plugin.
// v4: 2-column cards like the original list rows (icon left, name +
// version right), whole card tappable. Keeps v3 anti-hang design:
// no periodic timer, no full rescans, grid only after user taps toggle.
// App list (incl. version) scanned once, cached.
// Only libobjc + libSystem linked (system paths); UIKit/Foundation classes
// fetched at runtime via objc_getClass.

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
typedef struct { CGFloat a, b, c, d, tx, ty; } AffineTransform_;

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
extern unsigned long strlen(const char *);
extern const char *class_getName(Class cls);
extern Class object_getClass(id obj);
extern char *strstr(const char *, const char *);
extern void *dlsym(void *handle, const char *symbol);
extern void *dlopen(const char *path, int mode);
typedef struct dispatch_queue_s *dispatch_queue_t;
extern struct dispatch_queue_s _dispatch_main_q;
extern void dispatch_async_f(dispatch_queue_t q, void *ctx, void (*fn)(void *));
typedef unsigned long long dispatch_time_t;
extern dispatch_time_t dispatch_time(dispatch_time_t when, long long delta);
extern void dispatch_after_f(dispatch_time_t when, dispatch_queue_t q,
                             void *ctx, void (*fn)(void *));
static void refresh(void);
static void scheduleColdCacheLoad(void);
static BOOL ensureInstalled(void);
static void installCallback(void *ctx);
static void rescanApps(void);
static BOOL appsCountChanged(void);
static void scheduleAddFlowCheck(void);
static BOOL addFlowPresentedActive(void);
static void finishAddFlow(void);
static void presentGridAddPicker(void);
static void dragEnd(BOOL cancelled);
static BOOL isPluginView(id v);
static id symbolImage(const char *name);
static void showFolderPanel(id token);
static void showFolderAddPanel(void);
static void showFolderRemovePanel(void);
static void hideFolderPanel(void);
static void launchAppFolderFrom(id folder, id sender);
static void hideSettings(void);
static BOOL showSettingsPanel(void);
static BOOL privacyRestoreSettingsAfterAuth(void);
static void privacyDismissSettingsAfterApply(void);
static double nowSeconds(void);
static BOOL privacyRestoreWindowActive(void);
static void privacyDisarmRestoreWindow(void);
static void updatePageIndicator(void);
static void hidePageIndicator(void);
static NSInteger displayPageCount(void);
static NSInteger privacyPageIndex(void);
static NSInteger normalPageCount(void);
static NSInteger pageItemCount(NSInteger pg);
static NSInteger realForDisplayPage(NSInteger pg);
static NSInteger displayForRealPage(NSInteger pg);
static NSInteger homeDisplayPage(void);
static void loadEditModeOnce(void);
static void savePrefs(void);
static void applyNavLayout(void);
static BOOL arrContains(id arr, id obj);
static void setJiggleMode(BOOL on);
static void hideMenu(void);
static BOOL appInAnyFolder(id appFolder);
static void showPanel(NSInteger panelMode);
static void dragHoverClear(void);
static void cancelTransientState(BOOL closePanels);
static void flushDeferredScanDone(void);
static BOOL guestForegroundActive(void);
static CGFloat topPadForPage(NSInteger pg, CGFloat width, CGFloat height);
static void updateCardLongPressDurations(void);
static void applyWiggleToCards(void);
static id runningAppSet(void);
static BOOL itemIsRunning(NSUInteger idx, id set);
static void updateRunningDots(void);
static id editAppGroupLiveContainerDir(void); // defined with edit actions below

// The modules provide their own memory functions (proven link
// setup), so make them word/vector-wide instead of byte loops:
// scans, plist parsing and image work all copy through these.
// no_builtin keeps -O2 from turning the loops back into calls to
// themselves. memmove uses single 16-byte chunks (load completes
// before the store) so overlapping ranges stay correct.
typedef unsigned char lc_v16 __attribute__((vector_size(16), aligned(1)));
__attribute__((no_builtin("memcpy")))
void *memcpy(void *dst, const void *src, unsigned long n) {
    unsigned char *d = dst; const unsigned char *s = src;
    while (n >= 64) {
        *(lc_v16 *)d = *(const lc_v16 *)s;
        *(lc_v16 *)(d + 16) = *(const lc_v16 *)(s + 16);
        *(lc_v16 *)(d + 32) = *(const lc_v16 *)(s + 32);
        *(lc_v16 *)(d + 48) = *(const lc_v16 *)(s + 48);
        d += 64; s += 64; n -= 64;
    }
    while (n >= 16) {
        *(lc_v16 *)d = *(const lc_v16 *)s;
        d += 16; s += 16; n -= 16;
    }
    while (n--) *d++ = *s++;
    return dst;
}
__attribute__((no_builtin("memset")))
void *memset(void *dst, int c, unsigned long n) {
    unsigned char *d = dst;
    lc_v16 v = (lc_v16){0} + (unsigned char)c;
    while (n >= 64) {
        *(lc_v16 *)d = v; *(lc_v16 *)(d + 16) = v;
        *(lc_v16 *)(d + 32) = v; *(lc_v16 *)(d + 48) = v;
        d += 64; n -= 64;
    }
    while (n >= 16) { *(lc_v16 *)d = v; d += 16; n -= 16; }
    while (n--) *d++ = (unsigned char)c;
    return dst;
}
__attribute__((no_builtin("memmove")))
void *memmove(void *dst, const void *src, unsigned long n) {
    unsigned char *d = dst; const unsigned char *s = src;
    if (d == s || n == 0) return dst;
    if (d < s) {
        while (n >= 16) {
            *(lc_v16 *)d = *(const lc_v16 *)s;
            d += 16; s += 16; n -= 16;
        }
        while (n--) *d++ = *s++;
    } else {
        d += n; s += n;
        while (n >= 16) {
            d -= 16; s -= 16; n -= 16;
            *(lc_v16 *)d = *(const lc_v16 *)s;
        }
        while (n--) *--d = *--s;
    }
    return dst;
}

// ---- msg helpers (all nil-safe; respondsToSelector checked where risky) ----
// Speed: every message helper used to re-register its selector (hash
// lookup) plus a respondsToSelector: round trip. Cache selectors by
// literal pointer in a small open-addressing table; spinlock because
// scan/parse work runs on background threads too.
static volatile int gSelLock = 0;
static const char *gSelKeys[512];
static SEL gSelVals[512];
static SEL S(const char *n) {
    unsigned long h = ((unsigned long)n >> 4) & 511;
    // Lock-free fast path: entries are published value-first then
    // key with release stores, so a key seen with acquire ordering
    // always has its value ready. The spinlock only serializes
    // first-time inserts (background scan threads included).
    for (int i = 0; i < 512; i++) {
        unsigned long slot = (h + i) & 511;
        const char *key = __atomic_load_n(&gSelKeys[slot], __ATOMIC_ACQUIRE);
        if (key == n)
            return __atomic_load_n(&gSelVals[slot], __ATOMIC_ACQUIRE);
        if (!key) break;
    }
    while (__sync_lock_test_and_set(&gSelLock, 1)) { }
    for (int i = 0; i < 512; i++) {
        unsigned long slot = (h + i) & 511;
        if (gSelKeys[slot] == n) { SEL v = gSelVals[slot]; __sync_lock_release(&gSelLock); return v; }
        if (!gSelKeys[slot]) {
            SEL v = sel_registerName(n);
            __atomic_store_n(&gSelVals[slot], v, __ATOMIC_RELEASE);
            __atomic_store_n(&gSelKeys[slot], n, __ATOMIC_RELEASE);
            __sync_lock_release(&gSelLock); return v;
        }
    }
    __sync_lock_release(&gSelLock);
    return sel_registerName(n);
}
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
static const char *gClsKeys[128];
static id gClsVals[128];
static id CLS(const char *n) {
    unsigned long h = ((unsigned long)n >> 4) & 127;
    // Lock-free fast path, same publication order as S(): value is
    // release-stored before the key, so an acquire-loaded matching
    // key always has its class ready. Only first-time inserts take
    // the spinlock (background scan/parse threads included). A
    // class that does not exist yet is still never cached.
    for (int i = 0; i < 128; i++) {
        unsigned long slot = (h + i) & 127;
        const char *key = __atomic_load_n(&gClsKeys[slot], __ATOMIC_ACQUIRE);
        if (key == n)
            return __atomic_load_n(&gClsVals[slot], __ATOMIC_ACQUIRE);
        if (!key) break;
    }
    while (__sync_lock_test_and_set(&gSelLock, 1)) { }
    for (int i = 0; i < 128; i++) {
        unsigned long slot = (h + i) & 127;
        if (gClsKeys[slot] == n && gClsVals[slot]) { id v = gClsVals[slot]; __sync_lock_release(&gSelLock); return v; }
        if (!gClsKeys[slot]) {
            id v = (id)objc_getClass(n);
            if (v) {
                __atomic_store_n(&gClsVals[slot], v, __ATOMIC_RELEASE);
                __atomic_store_n(&gClsKeys[slot], n, __ATOMIC_RELEASE);
            }
            __sync_lock_release(&gSelLock); return v;
        }
    }
    __sync_lock_release(&gSelLock);
    return (id)objc_getClass(n);
}
static id nsstr(const char *s) {
    id c = CLS("NSString");
    return c ? ((id (*)(id, SEL, const char *))objc_msgSend)(c, S("stringWithUTF8String:"), s) : NULL;
}
static id retain(id o) { return o ? M(o, "retain") : NULL; }
static CGRect rectMake(CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
    CGRect r; r.origin.x = x; r.origin.y = y; r.size.width = w; r.size.height = h; return r;
}
static BOOL rectEqual(CGRect a, CGRect b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y &&
           a.size.width == b.size.width && a.size.height == b.size.height;
}
typedef struct { CGFloat top, left, bottom, right; } EdgeInsets_;
static CGFloat safeTopOf(id view) {
    if (!view || !responds(view, "safeAreaInsets")) return 47;
    EdgeInsets_ in = ((EdgeInsets_ (*)(id, SEL))objc_msgSend)(view, S("safeAreaInsets"));
    return in.top > 0 ? in.top : 20;
}
static BOOL isKind(id o, const char *cls) {
    if (!o) return NO;
    Class c = (Class)CLS(cls);
    return c && responds(o, "isKindOfClass:") &&
           ((BOOL (*)(id, SEL, Class))objc_msgSend)(o, S("isKindOfClass:"), c);
}

// ---- native motion (global): spring curves, momentum, refresh rate ----
// Every plugin animation runs through the system spring animator
// (compositor-driven, adapts to the display refresh rate incl.
// ProMotion) instead of the legacy beginAnimations ease curves,
// and every scroll view gets native momentum: Normal rate for
// free scrolling, Fast rate for paging, touches delivered with
// no delay and cancelled by scrolling (home-screen feel).
// CA animations explicitly request an 80-120Hz frame-rate range
// so nothing is capped at 60Hz on ProMotion hosts that allow it.
typedef struct { float minimum, maximum, preferred; } LCFrameRateRange_;
static void setNativeFrameRate(id anim) {
    if (!anim || !responds(anim, "setPreferredFrameRateRange:")) return;
    LCFrameRateRange_ r; r.minimum = 80; r.maximum = 120; r.preferred = 120;
    ((void (*)(id, SEL, LCFrameRateRange_))objc_msgSend)(
        anim, S("setPreferredFrameRateRange:"), r);
}

static void setNativeTiming(id anim, const char *name) {
    // CA animations default to linear: blink/toast/jiggle endpoints
    // snapped. Native curves: easeInEaseOut breathing, easeOut in.
    id tfCls = CLS("CAMediaTimingFunction");
    if (!anim || !tfCls || !responds(tfCls, "functionWithName:") ||
        !responds(anim, "setTimingFunction:")) return;
    id tf = M1(tfCls, "functionWithName:", nsstr(name));
    if (tf) MV1(anim, "setTimingFunction:", tf);
}
typedef struct { void *isa; int flags; int reserved;
                 void *invoke; void *descriptor; } LCAnimBlock;
static struct { unsigned long reserved; unsigned long size; }
    gAnimBlockDesc = {0, sizeof(LCAnimBlock)};
static void (*gAnimFn)(void *) = NULL;
static void *gAnimCtx = NULL;
static void animBlockInvoke(void *block) {
    (void)block;
    if (gAnimFn) gAnimFn(gAnimCtx);
}
// The animations block runs synchronously inside the UIKit call
// to capture model values, so a stack ctx + one shared global
// block is safe on the main thread. Returns NO when the spring
// API is unavailable; callers keep their legacy fallback.
static BOOL nativeSpring(double duration, double delay, double damping,
                         double velocity, void (*fn)(void *), void *ctx) {
    id ui = CLS("UIView");
    const char *sel = "animateWithDuration:delay:usingSpringWithDamping:"
                      "initialSpringVelocity:options:animations:completion:";
    if (!ui || !fn || !responds(ui, sel)) return NO;
    static LCAnimBlock block;
    block.isa = dlsym((void *)-2, "_NSConcreteGlobalBlock");
    if (!block.isa) return NO;
    block.flags = 1 << 28; // BLOCK_IS_GLOBAL
    block.reserved = 0;
    block.invoke = (void *)animBlockInvoke;
    block.descriptor = &gAnimBlockDesc;
    gAnimFn = fn; gAnimCtx = ctx;
    // AllowUserInteraction | BeginFromCurrentState
    ((void (*)(id, SEL, double, double, double, double, NSUInteger, id, id))
        objc_msgSend)(ui, S(sel), duration, delay, damping, velocity,
                      (NSUInteger)((1 << 1) | (1 << 2)), (id)&block, NULL);
    gAnimFn = NULL; gAnimCtx = NULL;
    return YES;
}
typedef struct { id view; CGFloat scale; CGFloat alpha; BOOL useAlpha; }
    LCScaleCtx;
static void scaleInvoke(void *ctx) {
    LCScaleCtx *c = (LCScaleCtx *)ctx;
    if (!c || !c->view) return;
    AffineTransform_ tr = {c->scale, 0, 0, c->scale, 0, 0};
    if (responds(c->view, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            c->view, S("setTransform:"), tr);
    if (c->useAlpha) MVD(c->view, "setAlpha:", c->alpha);
}
typedef struct { id view; } LCPanelCtx;
static void panelInvoke(void *ctx) {
    LCPanelCtx *c = (LCPanelCtx *)ctx;
    if (!c || !c->view) return;
    MVD(c->view, "setAlpha:", 1);
    AffineTransform_ tr = {1, 0, 0, 1, 0, 0};
    if (responds(c->view, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            c->view, S("setTransform:"), tr);
}
// Scrolling must start from an icon/card, not only from blank
// gaps (home-screen feel). Card buttons receive the touch at
// once (delaysContentTouches=NO, immediate press highlight),
// and UIScrollView's default touchesShouldCancelInContentView:
// returns NO for UIControl content -- which does not just keep
// the button tracking, it prevents the scroll from starting at
// all. So a swipe beginning on a card never paged main/sub
// screens, while blank areas paged fine. This subclass always
// allows cancelling the content touch once the finger moves
// far enough to scroll; a still tap / long-press is untouched
// because the scroll view only asks at scroll initiation.
static BOOL gridScrollShouldCancel(id self, SEL cmd, id view) {
    (void)self; (void)cmd; (void)view;
    return YES;
}
static id gridScrollViewClass(void) {
    Class cls = objc_getClass("LCSimpleGridScrollView");
    if (cls) return (id)cls;
    Class sup = objc_getClass("UIScrollView");
    if (!sup) return NULL;
    cls = objc_allocateClassPair(sup, "LCSimpleGridScrollView", 0);
    if (!cls) return (id)sup; // fall back: plain scroll view
    class_addMethod(cls, S("touchesShouldCancelInContentView:"),
                    (IMP)gridScrollShouldCancel, "B@:@");
    objc_registerClassPair(cls);
    return (id)cls;
}
// Native scroll momentum + touch feel for every plugin scroll
// view. Paging surfaces settle one page at the Fast rate (home
// screen); free-scrolling surfaces glide at the Normal rate.
static void tuneNativeScroll(id sv, BOOL paging) {
    if (!sv) return;
    MVB(sv, "setBounces:", YES);
    MVB(sv, "setDirectionalLockEnabled:", YES);
    MVB(sv, "setDelaysContentTouches:", NO);
    MVB(sv, "setCanCancelContentTouches:", YES);
    if (responds(sv, "setDecelerationRate:")) {
        CGFloat want = paging ? 0.99 : 0.998;
        CGFloat rate = responds(sv, "decelerationRate")
            ? ((CGFloat (*)(id, SEL))objc_msgSend)(sv, S("decelerationRate"))
            : 0;
        if (rate != want)
            ((void (*)(id, SEL, CGFloat))objc_msgSend)(
                sv, S("setDecelerationRate:"), want);
    }
}
// Display-link auto-scroll (drag reorder edge scroll): steps on
// every display frame at an 80-120Hz preferred range instead of
// coarse 50-80ms timer jumps. The helper selector is the link
// target; its argument is the CADisplayLink (timestamp/duration).
static id makeAutoScrollLink(id target, const char *sel) {
    id cls = CLS("CADisplayLink");
    if (!cls || !target || !responds(cls, "displayLinkWithTarget:selector:"))
        return NULL;
    id link = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
        cls, S("displayLinkWithTarget:selector:"), target, S(sel));
    if (!link) return NULL;
    setNativeFrameRate(link);
    id runLoop = M(CLS("NSRunLoop"), "mainRunLoop");
    if (runLoop && responds(link, "addToRunLoop:forMode:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            link, S("addToRunLoop:forMode:"), runLoop,
            nsstr("kCFRunLoopCommonModes"));
    return retain(link);
}
static double autoScrollDelta(id link, double *lastTs) {
    double dt = 1.0 / 60.0;
    if (link && responds(link, "timestamp")) {
        double ts = ((double (*)(id, SEL))objc_msgSend)(link, S("timestamp"));
        if (*lastTs > 0 && ts > *lastTs) dt = ts - *lastTs;
        *lastTs = ts;
    }
    if (dt <= 0 || dt > 0.05) dt = 1.0 / 60.0;
    return dt;
}

static BOOL hasSuffix(id s, const char *suf) {
    return s && responds(s, "hasSuffix:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(s, S("hasSuffix:"), nsstr(suf));
}
static BOOL hasPrefix(id s, const char *pre) {
    return s && responds(s, "hasPrefix:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(s, S("hasPrefix:"), nsstr(pre));
}

// ---- state ----
static BOOL gEnabled = NO;          // grid mode, persisted (v11)
static BOOL gEditMode = NO;         // v10: long-press edit gate, persisted
static BOOL gFolderLongMode = YES;  // folder long-press menu gate, persisted
static BOOL gEditLoaded = NO;
static BOOL gAddFlowHidden = NO;    // v11: overlay temp-hidden for add flow
static double gAddFlowStart = 0;    // add-flow start time (poll timeout)
static BOOL gAddFlowSeenPresented = NO; // picker/menu was presented
static NSInteger gAddFlowQuietChecks = 0; // consecutive no-modal checks
static BOOL gAddFlowCheckScheduled = NO;
static double gAddFlowCheckAt = 0;  // stale-timer watchdog for the poll above
static NSInteger gScanGen = 0;      // scan generation (stale-scan watchdog)
static BOOL gScanDoneDeferred = NO; // scan finished mid-drag: apply after dragEnd
static NSInteger gScanDoneDeferredGen = 0;
static NSInteger gScanState = 0;    // 0 none, 1 scanning (bg), 2 done
static BOOL gRescanPending = NO;    // rescan requested while scanning
static double gLastScanStart = 0;   // entry-rescan throttle
static NSInteger gDataVersion = 0;  // bumped when app data changes
static NSInteger gBuiltVersion = -1;
static BOOL gBuiltDark = NO;
static BOOL gBuiltWall = NO;
static id gWallImage = NULL;        // downscaled wallpaper cache, retained
static BOOL gWallLoaded = NO;
static BOOL gWallFileExists = NO; // cached with gWallLoaded
static BOOL gWallOn = YES; // wallpaper on/off, persisted __wallOn__
static BOOL gWallAvgSet = NO;       // v11.5 wallpaper avg color cached
static CGFloat gWallAvgR = 0, gWallAvgG = 0, gWallAvgB = 0;
static id gCustomIcons = NULL;      // cached downscaled custom icons
static double gSuppressTapUntil = 0; // swallow tap after long-press menu
static CGPoint gTapDownPt = {0, 0};  // icon press-down point (release-execute)
static BOOL gTapDownValid = NO;
static id gTapDownSender = NULL;     // not retained; pointer compare only
static double gTapDownAt = 0;        // press-down time
static double gPageDragAt = 0;       // last page drag/decelerate scroll
static BOOL gRefreshing = NO;       // reentrancy guard
static BOOL gRefreshPending = NO;   // refresh requested while refreshing: rerun once
static BOOL gCancelNoRefresh = NO;  // dragEnd from transient-cancel: no host writes
static BOOL gScanned = NO;          // app list scanned once
static BOOL gGridBuilt = NO;
static NSInteger gBuildGen = 0;     // bumped per buildGrid (card sync cache key)
static NSInteger gLayoutMode = 0;   // 0=two, 1=four, 3=three, 4=native icons
static NSInteger gBuiltLayout = -1;
static id gHelper = NULL;
static id gOverlay = NULL;          // UIScrollView, retained
static id gSettingsBtn = NULL;      // single settings entry, retained
static id gAddBtn = NULL;           // header left button: add software
static BOOL gNavMode = YES;         // simple mode (App page only, no dock), __navMode__
static BOOL gOrbLongSettings = YES; // long-press orb opens its settings, __orbLongSettings__
static BOOL gPrivacyMode = NO;      // privacy screen hidden, __privacyMode__
static id gPrivacySwitch = NULL;    // privacy UISwitch (owned by panel)
static id gPageIndicator = NULL;    // house/dot/lock indicator, retained
static id gPrivacyField = NULL;     // password field (owned by panel)
static id gPrivacyField2 = NULL;    // confirm field (owned by panel)
static NSInteger gPrivacyPending = 0; // 1=disable privacy, 2=change password, 3=enable after set
static BOOL gPrivacyAuthBusy = NO;  // Face ID prompt in flight
static double gPrivacyAuthSince = 0; // watchdog: lost LA reply must not freeze grid
static BOOL gPrivacySettingsHiddenForAuth = NO; // settings hidden during Face ID
static NSInteger gPrivacyRestoreTries = 0; // bounded settings-restore retries
static double gPrivacyRestoreUntil = 0; // post-auth settings restore window
static NSInteger gPrivacyRestoreGen = 0; // invalidates stale restore asserts
static id gSettingsView = NULL;     // settings panel dim view, retained
static id gNewFolderBtn = NULL;     // new-folder button (owned by panel)
static id gWallView = NULL;         // wallpaper UIImageView, retained
static id gShadeView = NULL;        // dim shade over wallpaper, retained
static id gHeaderView = NULL;       // overlay's own title bar, retained
static NSInteger gCurrentPage = 0;  // current DISPLAY page (privacy first when visible)
static CGFloat gBuiltHeight = 0;
static CGFloat gHeaderHeight = 95; // safeTop + 48, set in refresh
static CGFloat gBottomArea = 150;  // v11.7 indicator+tab reserve (content pad)
static CGFloat gBuiltBottomArea = 0, gBuiltHeaderH = 0;
static CGFloat gBuiltTopPad = 0;
static id gMenuView = NULL;         // long-press menu overlay, retained
static id gGridAddToast = NULL;     // in-grid add/install toast, retained
static id gGridAddToastLabel = NULL;
static NSInteger gGridAddToastGen; // defined with toast state below
static id gRenameField = NULL;      // UITextField in rename panel, retained
static NSInteger gSelected = -1;     // selected app index for menu/rename/icon
// ---- folders: defs persisted __folders__ [{id,name,apps[]}]; a
// folder is a grid item token "__folder__:<id>" in gFolders/gPages,
// member apps are removed from the grid arrays (data kept in maps)
static id gFolderDefs = NULL;       // retained NSMutableArray<NSMutableDictionary>
static id gFolderView = NULL;       // folder panel dim view, retained
static id gFolderOpenId = NULL;     // retained id of open folder
static NSInteger gFolderMemberIdx = -1;
static id gFolderAddCandidates = NULL; // retained app-folder strings for add picker
static id gAppNameMap = NULL, gAppVerMap = NULL;     // folder -> name/version
static id gAppIconMap = NULL, gAppCustomMap = NULL;  // folder -> UIImage|NSNull
static id gAppColorMap = NULL;                       // folder -> UIColor|NSNull
static NSInteger gKnownAppCount = -1; // real .app count from last scan
static id gLastScanFolders = NULL, gLastScanSigs = NULL;
static id gLastScanNames = NULL, gLastScanVersions = NULL, gLastScanBundleIds = NULL;
static NSInteger gDragHoverIdx = -1;   // card under finger center (folder candidate)
static NSInteger gDragFolderTarget = -1; // armed after dwell: drop creates/joins folder
static double gDragHoverSince = 0;     // hover start (timestamp dwell, timer-independent)
static double gDragHoverDwell = 0.4;   // dwell needed for this hover target
static NSInteger gPickMode = 0;      // 0 = icon, 1 = wallpaper
static id gFolders = NULL;          // cached NSMutableArray<NSString*>
static id gNames = NULL;            // cached NSMutableArray<NSString*>
static id gVersions = NULL;         // cached NSMutableArray<NSString*>
static id gBundleIds = NULL;        // cached NSMutableArray<NSString*>
static id gSigs = NULL;             // per-app signature: folder|name|version|bundle|plist/icon mtime+size
static id gIcons = NULL;            // cached NSMutableArray<UIImage*|NSNull>
static CGFloat gBuiltWidth = 0;
static id gColors = NULL;           // cached card base colors (UIColor|NSNull)
static id gCardViews = NULL;        // v11.3 container view per app index
static id gRunningDots = NULL;      // red blinking running-dot per flattened idx (UIView|NSNull)
static id gRunningSet = NULL;       // cached running entry/bundle set, retained
static double gRunningSetAt = 0;    // cache stamp (throttle runningTasks)
static BOOL gRunningPollActive = NO; // 1s re-check chain while a dot shows
static BOOL gRunningDotsDelayed = NO; // coalesce +0.6s re-checks
static id gPageViews = NULL;        // v11.3 page containers
static id gPages = NULL;            // v11.8 NSMutableArray<NSMutableArray<NSString*>>
static id gSlots = NULL;            // free positions: token -> "row:col" (__slots__)
static NSInteger gSlotsMode = -1;   // layout mode slots belong to (__slotsMode__); -1 = legacy unknown
static id gSchemeLayouts = NULL;    // per-scheme memory: "0"/"1"/"3" -> {pages,privacy,slots}
static BOOL gSchemeSwitching = NO;  // mid scheme switch: do not snapshot
                                    // page 0 = home; gFolders is its flattening
static NSInteger gBuiltCols = 2;
static CGFloat gBuiltCellW = 0, gBuiltCellH = 0;
static CGFloat gBuiltStartX = 16; // centered grid block left edge
static CGFloat gBuiltRowGap = 12;    // fixed original row gap
static BOOL gDragging = NO, gDragMoved = NO;
static id gDragRecognizer = NULL; // owning long-press; other fingers ignored
static BOOL gDragFolderOnly = NO; // drag switch off: drag may only drop into a folder
static BOOL gLongMenuShown = NO; // edit/folder menu popped at long-press threshold
static BOOL gJiggleMode = NO; // iOS-native jiggle: long-press once, then drag any card continuously
static id gJiggleDoneBtn = NULL;
static id gJiggleTapGesture = NULL;
static id gJiggleHostTapGesture = NULL; // blank tap on host (header/dock gaps too)
static BOOL gWasOnApps = NO;        // v11.3 home screen: re-entry detection
static double gRotationGuardUntil = 0; // rotation settle window: keep page
static NSInteger gRotationKeepPage = -1; // display page held across rotation
static BOOL gEntryResetScroll = YES; // entry: reset vertical scroll only; page stays where user left it
static NSInteger gDragIdx = -1, gDragEdgeDir = 0;
// v11.8 drag target is (page, insertion pos within page, dragged item
// excluded); provisional = extra empty page created at the right edge
// during a drag, only kept if the app is dropped there.
static NSInteger gDragSrcPage = 0, gDragSrcPos = 0;
static NSInteger gDragTgtPage = 0;
static NSInteger gDragSrcSlot = 0, gDragTgtSlot = 0; // encoded row*16+col
static BOOL gDragSlotsReady = NO;
static BOOL gDragProvisional = NO;
static NSInteger gDragAutoDirY = 0;      // vertical auto-scroll direction
static BOOL gDragAutoScheduled = NO;
static id gDragAutoLink = NULL;          // CADisplayLink edge auto-scroll
static double gDragAutoLastTs = 0;
static void dragCancelAutoScroll(void);
static id gDragSnapshot = NULL;     // retained snapshot following finger
static CGPoint gDragStart = {0, 0}, gDragLast = {0, 0}, gDragOffset = {0, 0};
static BOOL gSwizzled = NO;
static NSInteger gLastKnownState = -2; // v11.4 last known pageState
static double gInstallTime = 0;       // v11.4 for unknown-state cover window
static BOOL gAssumeApps = NO;         // v11.4 willAppear of App VC
static BOOL gEarlyInstall = NO;       // v11.4 constructor sync phase
static BOOL gInstallDone = NO;        // full install ran (host only)
static BOOL gColdCachePending = NO;   // cache load deferred past frame 1
static BOOL gNotHost = NO;            // guest process: hooks pass through
static BOOL gGuestActive = NO;        // v11.9 guest app launched from grid
static BOOL gObserversInstalled = NO; // v11.9 lifecycle observers

// Cancel a pending performSelector timer on our helper (coalesce
// duplicate delayed calls; also the stale-timer recovery path).
static void cancelDelayed(const char *sel) {
    id nsObj = CLS("NSObject");
    if (gHelper && nsObj &&
        responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S(sel), NULL);
}
// After privacy open/close (Face ID reply), the settings panel is
// restored immediately -- but resign/active, view-appear and layout
// hooks queued around the Face ID prompt can land AFTER that restore
// and hide the panel again (cancelTransientState / stale-dim sweep),
// with nothing left to re-show it: settings looked like it never
// came back. Arm a short restore window on every privacy apply /
// auth completion: panel-hiding paths skip the settings panel while
// it is active, and delayed asserts re-show it if it is not actually
// visible in a window. Manual close / leaving the page disarms it.
static BOOL privacyRestoreWindowActive(void) {
    return gPrivacyRestoreUntil > 0 &&
           nowSeconds() < gPrivacyRestoreUntil;
}
static void privacyDisarmRestoreWindow(void) {
    gPrivacyRestoreUntil = 0;
    gPrivacyRestoreGen++; // stale asserts become no-ops
}
// Rotation page-keep guard. Rotating on a sub/privacy screen kept
// jumping home despite the refresh-side guards: the paging scroll
// view snaps the old offset to the nearest page at the NEW width
// (sub offset 2x390 -> 1x844 = home) and scrollViewDidScroll --
// which had no rotation guard at all -- adopted that snapped page
// as gCurrentPage. A known state==0 misread mid-rotation could
// also clear gWasOnApps so the next refresh counted as re-entry
// and landed home after the size had already settled. Arm this
// guard on every size change / willTransition: while active,
// non-user scroll events cannot change the page, entry-home is
// suppressed, and the held page is re-asserted. A real user page
// drag (isDragging) disarms it immediately.
static BOOL rotationGuardActive(void) {
    return gRotationGuardUntil > 0 &&
           nowSeconds() < gRotationGuardUntil;
}
static void armRotationGuard(void) {
    if (!rotationGuardActive() || gRotationKeepPage < 0)
        gRotationKeepPage = gCurrentPage;
    gRotationGuardUntil = nowSeconds() + 3.0;
}
static id documentsPath(void) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (!fm || !responds(fm, "URLsForDirectory:inDomains:")) return NULL;
    id urls = ((id (*)(id, SEL, NSUInteger, NSUInteger))objc_msgSend)(
        fm, S("URLsForDirectory:inDomains:"), 9, 1); // Documents, UserDomain
    return MCount(urls) ? M(MAt(urls, 0), "path") : NULL;
}
static id appsDirPath(void) {
    id docs = documentsPath();
    return docs ? M1(docs, "stringByAppendingPathComponent:", nsstr("Applications")) : NULL;
}
static id customDirPath(void) {
    id docs = documentsPath();
    return docs ? M1(docs, "stringByAppendingPathComponent:", nsstr("LCSimpleGrid")) : NULL;
}
static void ensureCustomDir(void) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id dir = customDirPath();
    if (!fm || !dir) return;
    if (responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            dir, YES, NULL, NULL);
    id icons = M1(dir, "stringByAppendingPathComponent:", nsstr("icons"));
    if (icons && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            icons, YES, NULL, NULL);
}
static id customPlistPath(void) {
    id dir = customDirPath();
    return dir ? M1(dir, "stringByAppendingPathComponent:", nsstr("custom.plist")) : NULL;
}
static id loadCustomNames(void) {
    id path = customPlistPath();
    id cls = CLS("NSMutableDictionary");
    id d = NULL;
    if (cls && path && responds(cls, "dictionaryWithContentsOfFile:"))
        d = ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), path);
    if (!d && cls) d = M(cls, "dictionary");
    return d;
}

// ---- folder definitions ----
static BOOL isFolderToken(id s) {
    return s && isKind(s, "NSString") && hasPrefix(s, "__folder__:");
}
static id folderIdFromToken(id token) {
    if (!isFolderToken(token) || !responds(token, "substringFromIndex:"))
        return NULL;
    return ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
        token, S("substringFromIndex:"), 11);
}
static id tokenForFolderId(id fid) {
    return fid ? M1(nsstr("__folder__:"), "stringByAppendingString:", fid) : NULL;
}
static id loadFolderDefs(void) {
    if (gFolderDefs) MV(gFolderDefs, "release");
    gFolderDefs = retain(M(CLS("NSMutableArray"), "array"));
    id dict = loadCustomNames();
    id saved = dict ? M1(dict, "objectForKey:", nsstr("__folders__")) : NULL;
    if (!gFolderDefs || !isKind(saved, "NSArray")) return gFolderDefs;
    for (NSUInteger i = 0; i < MCount(saved); i++) {
        id d = MAt(saved, i);
        if (!isKind(d, "NSDictionary")) continue;
        id fid = M1(d, "objectForKey:", nsstr("id"));
        id name = M1(d, "objectForKey:", nsstr("name"));
        id apps = M1(d, "objectForKey:", nsstr("apps"));
        if (!isKind(fid, "NSString") || !isKind(name, "NSString")) continue;
        id def = M(CLS("NSMutableDictionary"), "dictionary");
        id appList = M(CLS("NSMutableArray"), "array");
        if (!def || !appList) continue;
        if (isKind(apps, "NSArray"))
            for (NSUInteger j = 0; j < MCount(apps); j++) {
                id a = MAt(apps, j);
                if (isKind(a, "NSString") && hasSuffix(a, ".app") &&
                    !arrContains(appList, a))
                    MV1(appList, "addObject:", a);
            }
        ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"), fid, nsstr("id"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"), name, nsstr("name"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"), appList, nsstr("apps"));
        MV1(gFolderDefs, "addObject:", def);
    }
    return gFolderDefs;
}
static void saveFolderDefs(void) {
    if (!gFolderDefs) return;
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    if (!dict || !responds(dict, "setObject:forKey:")) return;
    id copy = M(CLS("NSMutableArray"), "array");
    for (NSUInteger i = 0; i < MCount(gFolderDefs); i++) {
        id def = MAt(gFolderDefs, i);
        id apps = M1(def, "objectForKey:", nsstr("apps"));
        id d = M(CLS("NSMutableDictionary"), "dictionary");
        if (!d) continue;
        ((void (*)(id, SEL, id, id))objc_msgSend)(d, S("setObject:forKey:"),
            M1(def, "objectForKey:", nsstr("id")), nsstr("id"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(d, S("setObject:forKey:"),
            M1(def, "objectForKey:", nsstr("name")), nsstr("name"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(d, S("setObject:forKey:"),
            (apps && responds(apps, "copy")) ? M(apps, "copy") : M(CLS("NSMutableArray"), "array"),
            nsstr("apps"));
        MV1(copy, "addObject:", d);
    }
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        dict, S("setObject:forKey:"), copy, nsstr("__folders__"));
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            dict, S("writeToFile:atomically:"), path, YES);
}

static id folderDefById(id fid) {
    if (!fid || !gFolderDefs) return NULL;
    for (NSUInteger i = 0; i < MCount(gFolderDefs); i++) {
        id def = MAt(gFolderDefs, i);
        id d = M1(def, "objectForKey:", nsstr("id"));
        if (d && responds(d, "isEqual:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(d, S("isEqual:"), fid))
            return def;
    }
    return NULL;
}
static id folderDefByToken(id token) {
    return folderDefById(folderIdFromToken(token));
}
static id folderApps(id def) {
    id apps = def ? M1(def, "objectForKey:", nsstr("apps")) : NULL;
    return isKind(apps, "NSArray") ? apps : NULL;
}
// ---- running-app red dot ----
// Background-open apps get a small soft-red blinking dot at
// the card's bottom-right corner (user-circled position).
// Source of truth is the gesture module's LCOrbitMultitask
// runningTasks (same list the card deck shows): each task dict
// carries "path" (the .app entry, exactly gFolders' spelling)
// and "bundle" (bundle id, gBundleIds' spelling). Both go into
// one set so either spelling matches. Throttled: runningTasks
// rebuilds task dicts per call, refresh() fires far more often.
static BOOL strNonEmpty(id s) {
    return isKind(s, "NSString") && responds(s, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(s, S("length")) > 0;
}
static id runningAppSet(void) {
    double now = nowSeconds();
    if (gRunningSet && now - gRunningSetAt < 0.4) return gRunningSet;
    id set = M(CLS("NSMutableSet"), "set");
    id cls = CLS("LCOrbitMultitask");
    id tasks = (cls && responds(cls, "runningTasks"))
        ? M(cls, "runningTasks") : NULL;
    for (NSUInteger i = 0; i < MCount(tasks); i++) {
        id task = MAt(tasks, i);
        if (!isKind(task, "NSDictionary")) continue;
        id path = M1(task, "objectForKey:", nsstr("path"));
        if (strNonEmpty(path))
            MV1(set, "addObject:", path);
        id bundle = M1(task, "objectForKey:", nsstr("bundle"));
        if (strNonEmpty(bundle))
            MV1(set, "addObject:", bundle);
    }
    if (gRunningSet) MV(gRunningSet, "release");
    gRunningSet = retain(set);
    gRunningSetAt = now;
    return gRunningSet;
}
static BOOL setHas(id set, id obj) {
    return set && obj && responds(set, "containsObject:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(set, S("containsObject:"), obj);
}
static BOOL itemIsRunning(NSUInteger idx, id set) {
    if (!set || !gFolders || idx >= MCount(gFolders)) return NO;
    id item = MAt(gFolders, idx);
    if (isFolderToken(item)) {
        // folder card: dot when any member is running
        id apps = folderApps(folderDefByToken(item));
        for (NSUInteger i = 0; i < MCount(apps); i++)
            if (setHas(set, MAt(apps, i))) return YES;
        return NO;
    }
    if (setHas(set, item)) return YES;
    id bid = idx < MCount(gBundleIds) ? MAt(gBundleIds, idx) : NULL;
    return strNonEmpty(bid) && setHas(set, bid);
}
// Blink animation only while the dot is actually visible.
// Every card used to carry a forever opacity animation even
// hidden: dozens of live animations for CA to evaluate on
// every paging frame, for dots nobody could see.
static void setRunningDotBlink(id dot, BOOL on) {
    if (!dot) return;
    id layer = M(dot, "layer");
    if (!layer) return;
    if (!on) {
        if (responds(layer, "removeAnimationForKey:"))
            MV1(layer, "removeAnimationForKey:", nsstr("lcRunningBlink"));
        return;
    }
    if (responds(layer, "animationForKey:") &&
        M1(layer, "animationForKey:", nsstr("lcRunningBlink")))
        return; // already blinking, keep phase
    id animCls = CLS("CABasicAnimation");
    id numCls = CLS("NSNumber");
    if (!animCls || !numCls ||
        !responds(animCls, "animationWithKeyPath:")) return;
    id anim = M1(animCls, "animationWithKeyPath:", nsstr("opacity"));
    if (!anim) return;
    MV1(anim, "setFromValue:",
        ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 1.0));
    MV1(anim, "setToValue:",
        ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 0.25));
    MVD(anim, "setDuration:", 0.8);
    setNativeFrameRate(anim);
    setNativeTiming(anim, "easeInEaseOut");
    MVB(anim, "setAutoreverses:", YES);
    if (responds(anim, "setRepeatCount:"))
        ((void (*)(id, SEL, float))objc_msgSend)(
            anim, S("setRepeatCount:"), 1e30f);
    if (responds(layer, "addAnimation:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            layer, S("addAnimation:forKey:"),
            anim, nsstr("lcRunningBlink"));
}
// Small soft-red blinking dot at the card's bottom-right
// corner (8pt inset). Added to the card container (below the
// tap button which is transparent); interaction off.
static id makeRunningDot(CGFloat cardW, CGFloat cardH) {
    id dot = M(CLS("UIView"), "alloc");
    if (!dot) return NULL;
    dot = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        dot, S("initWithFrame:"),
        rectMake(cardW - 18, cardH - 18, 10, 10));
    // Muted rose red, not a harsh pure red (user request).
    id red = NULL;
    if (responds(CLS("UIColor"), "colorWithRed:green:blue:alpha:"))
        red = ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
            CLS("UIColor"), S("colorWithRed:green:blue:alpha:"),
            0.90, 0.42, 0.44, 0.95);
    MV1(dot, "setBackgroundColor:", red);
    id layer = M(dot, "layer");
    MVD(layer, "setCornerRadius:", 5);
    MVD(layer, "setBorderWidth:", 1.5);
    id white = M(CLS("UIColor"), "whiteColor");
    if (white && responds(white, "colorWithAlphaComponent:"))
        white = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
            white, S("colorWithAlphaComponent:"), 0.9);
    if (white && responds(white, "CGColor"))
        MV1(layer, "setBorderColor:", M(white, "CGColor"));
    MVB(dot, "setUserInteractionEnabled:", NO);
    MVB(dot, "setHidden:", YES);
    MVL(dot, "setTag:", 9911); // folder-member dots found by tag
    // No blink animation at creation: setRunningDotBlink adds
    // it when a sync actually shows the dot.
    return dot; // caller adds + releases
}
// YES while the user is actively scrolling the App page
// (horizontal paging overlay or a vertical page, finger down
// or momentum deceleration). Heavy main-thread work that can
// wait -- applying a finished app scan (full card rebuild),
// the running-dot re-check (runningTasks rescans the app
// inventory and resolves symlinks per installed app on the
// main thread) -- is deferred until the scroll settles, so
// it cannot land mid-swipe as a visible hitch. Native home
// screen likewise never rebuilds icons under the finger.
static BOOL gridScrolling(void) {
    if (gOverlay && !MB(gOverlay, "isHidden") &&
        (MB(gOverlay, "isDragging") || MB(gOverlay, "isDecelerating")))
        return YES;
    for (NSUInteger i = 0; i < MCount(gPageViews); i++) {
        id pv = MAt(gPageViews, i);
        if (pv && (MB(pv, "isDragging") || MB(pv, "isDecelerating")))
            return YES;
    }
    return NO;
}
// Killing a background app (swipe-up in the deck / kill-all)
// happens in the deck's own window: the host App page underneath
// never disappears, so no appear/layout hook fires on return and
// refresh() may not run at all -- the dot kept blinking for an
// already-exited app. Two nets: the deck-dismiss notification
// (helperRunningDotsSync) re-syncs immediately, and while any
// dot is visible on the App page a 1s re-check chain runs until
// no dot remains, so a state change landing after the last
// refresh (async close, native task list lag) still clears it.
static void runningPollTick(void *ctx) {
    (void)ctx;
    gRunningPollActive = NO;
    if (!gWasOnApps) return;
    if (gOverlay && MB(gOverlay, "isHidden")) return;
    if (gridScrolling()) {
        // Do not run the inventory rescan under the finger;
        // retry shortly after the scroll settles. The dot
        // still clears ~0.35s after scrolling stops.
        gRunningPollActive = YES;
        dispatch_after_f(dispatch_time(0, 350000000LL),
                         &_dispatch_main_q, NULL, runningPollTick);
        return;
    }
    updateRunningDots();
}
static void scheduleRunningPoll(void) {
    if (gRunningPollActive) return;
    gRunningPollActive = YES;
    dispatch_after_f(dispatch_time(0, 1000000000LL), &_dispatch_main_q,
                     NULL, runningPollTick);
}
// Folder-member dots carry their app entry in
// accessibilityIdentifier; re-sync them too when the folder
// panel is open (it can sit under the deck while apps are
// killed, so its dots would otherwise stay stale).
static void syncFolderRunningDots(id view, id set, BOOL *anyVisible, int depth) {
    if (!view || depth > 8) return;
    if (responds(view, "tag") &&
        ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag")) == 9911) {
        id entry = M(view, "accessibilityIdentifier");
        if (strNonEmpty(entry)) {
            BOOL show = setHas(set, entry);
            if (show) *anyVisible = YES;
            if (MB(view, "isHidden") == show)
                MVB(view, "setHidden:", !show);
            setRunningDotBlink(view, show);
        }
    }
    id subs = M(view, "subviews");
    for (NSUInteger i = 0; i < MCount(subs); i++)
        syncFolderRunningDots(MAt(subs, i), set, anyVisible, depth + 1);
}
// Re-apply dot visibility to the built cards without a rebuild:
// returning from a guest / the card deck lands here via refresh.
static void updateRunningDots(void) {
    if (!gRunningDots || !gFolders) return;
    id set = runningAppSet();
    NSUInteger n = MCount(gRunningDots);
    if (n > MCount(gFolders)) n = MCount(gFolders);
    BOOL anyVisible = NO;
    for (NSUInteger i = 0; i < n; i++) {
        id dot = MAt(gRunningDots, i);
        if (!dot || isKind(dot, "NSNull")) continue;
        BOOL show = itemIsRunning(i, set);
        if (show) anyVisible = YES;
        if (MB(dot, "isHidden") == show)
            MVB(dot, "setHidden:", !show);
        setRunningDotBlink(dot, show);
    }
    if (gFolderView && !MB(gFolderView, "isHidden") &&
        M(gFolderView, "superview"))
        syncFolderRunningDots(gFolderView, set, &anyVisible, 0);
    if (anyVisible && gWasOnApps) scheduleRunningPoll();
}
// Delayed re-check entry: clears the coalesce flag only when the
// delayed tick itself runs, so refresh's immediate sync cannot
// re-arm a fresh +0.6s dispatch on every hook (they stacked up).
static void runningDotsDelayedTick(void *ctx) {
    (void)ctx;
    if (gridScrolling()) {
        // Same deferral as the poll: keep the coalesce flag
        // set and retry after the scroll settles instead of
        // rescanning the inventory mid-swipe.
        dispatch_after_f(dispatch_time(0, 350000000LL),
                         &_dispatch_main_q, NULL,
                         runningDotsDelayedTick);
        return;
    }
    gRunningDotsDelayed = NO;
    updateRunningDots();
}
static id folderCountText(NSUInteger n) {
    id numCls = CLS("NSNumber");
    id num = (numCls && responds(numCls, "numberWithUnsignedInteger:"))
        ? ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
              numCls, S("numberWithUnsignedInteger:"), n) : NULL;
    id s = num ? M(num, "stringValue") : nsstr("0");
    return s ? s : nsstr("");
}
// "x \xe5\xba\x94\xe7\x94\xa8" (x apps) for under the folder
// name: number plus the short noun, nothing else.
static id folderCountLabelText(NSUInteger n) {
    id s = folderCountText(n);
    if (!s) return nsstr("");
    id t = M1(s, "stringByAppendingString:",
              nsstr(" \xe5\xba\x94\xe7\x94\xa8"));
    return t ? t : s;
}
static id newFolderId(void) {
    id dateCls = CLS("NSDate");
    double t = (dateCls && responds(dateCls, "timeIntervalSinceReferenceDate"))
        ? ((double (*)(id, SEL))objc_msgSend)(dateCls, S("timeIntervalSinceReferenceDate")) : 0;
    id numCls = CLS("NSNumber");
    id num = (numCls && responds(numCls, "numberWithLongLong:"))
        ? ((id (*)(id, SEL, long long))objc_msgSend)(
              numCls, S("numberWithLongLong:"), (long long)(t * 1000.0)) : NULL;
    id base = num ? M(num, "stringValue") : nsstr("1");
    id fid = base;
    NSInteger extra = 0;
    while (folderDefById(fid)) {
        extra++;
        id n2 = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), extra);
        fid = M1(M1(base, "stringByAppendingString:", nsstr("-")),
                 "stringByAppendingString:", M(n2, "stringValue"));
    }
    return fid;
}
static id uniqueFolderName(void) {
    if (!gFolderDefs) loadFolderDefs();
    for (NSInteger n = 1; n < 100; n++) {
        id name = nsstr("文件夹");
        if (n > 1) {
            id numCls = CLS("NSNumber");
            id num = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), n);
            name = M1(M1(name, "stringByAppendingString:", nsstr(" ")),
                      "stringByAppendingString:", M(num, "stringValue"));
        }
        BOOL used = NO;
        for (NSUInteger i = 0; i < MCount(gFolderDefs); i++) {
            id d = M1(MAt(gFolderDefs, i), "objectForKey:", nsstr("name"));
            if (d && responds(d, "isEqual:") &&
                ((BOOL (*)(id, SEL, id))objc_msgSend)(d, S("isEqual:"), name))
                used = YES;
        }
        if (!used) return name;
    }
    return nsstr("文件夹");
}
static id createFolderDef(id name, id apps) {
    if (!gFolderDefs) loadFolderDefs();
    id def = M(CLS("NSMutableDictionary"), "dictionary");
    if (!def) return NULL;
    ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"),
        newFolderId(), nsstr("id"));
    ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"),
        name ? name : uniqueFolderName(), nsstr("name"));
    ((void (*)(id, SEL, id, id))objc_msgSend)(def, S("setObject:forKey:"),
        apps ? apps : M(CLS("NSMutableArray"), "array"), nsstr("apps"));
    MV1(gFolderDefs, "addObject:", def);
    return def;
}
static id folderMemberIcon(id appFolder) {
    id icon = gAppCustomMap ? M1(gAppCustomMap, "objectForKey:", appFolder) : NULL;
    if (!icon || isKind(icon, "NSNull"))
        icon = gAppIconMap ? M1(gAppIconMap, "objectForKey:", appFolder) : NULL;
    return (icon && !isKind(icon, "NSNull")) ? icon : NULL;
}
// Folder card tint: average of member icon colors, then rendered
// through cardColorFromBase exactly like an app card (saturated,
// mode-adjusted, translucent glass). Empty folders return NULL and
// use the same fallback as an app with no icon.
static id folderBaseColor(id def) {
    id apps = folderApps(def);
    if (!apps || !gAppColorMap) return NULL;
    CGFloat sr = 0, sg = 0, sb = 0;
    NSInteger n = 0;
    for (NSUInteger i = 0; i < MCount(apps); i++) {
        id c = M1(gAppColorMap, "objectForKey:", MAt(apps, i));
        if (!c || isKind(c, "NSNull") ||
            !responds(c, "getRed:green:blue:alpha:")) continue;
        CGFloat r = 0, g = 0, b = 0, a = 1;
        if (!((BOOL (*)(id, SEL, CGFloat *, CGFloat *, CGFloat *, CGFloat *))objc_msgSend)(
                c, S("getRed:green:blue:alpha:"), &r, &g, &b, &a)) continue;
        sr += r; sg += g; sb += b; n++;
    }
    if (!n) return NULL;
    id cls = CLS("UIColor");
    if (!cls || !responds(cls, "colorWithRed:green:blue:alpha:")) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        cls, S("colorWithRed:green:blue:alpha:"),
        sr / n, sg / n, sb / n, 1.0);
}
static NSInteger gridIndexOfItem(id item) {
    if (!item || !gFolders) return -1;
    for (NSUInteger i = 0; i < MCount(gFolders); i++) {
        id a = MAt(gFolders, i);
        if (a == item || (a && responds(a, "isEqual:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqual:"), item)))
            return (NSInteger)i;
    }
    return -1;
}
static void removeGridItemAtIndex(NSInteger idx) {
    if (idx < 0) return;
    id *arrays[8] = {&gFolders, &gNames, &gVersions, &gBundleIds,
                     &gIcons, &gCustomIcons, &gColors, &gSigs};
    for (int k = 0; k < 8; k++) {
        id arr = *arrays[k];
        if (arr && (NSUInteger)idx < MCount(arr) &&
            responds(arr, "removeObjectAtIndex:"))
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                arr, S("removeObjectAtIndex:"), (NSUInteger)idx);
    }
}
// Re-insert a folder member into the grid arrays by hand (mirror
// of the add flow's manual removal). Do NOT rely on rescan for
// this: the raw scan is unchanged (the app was installed all
// along), so scanDone discards it as "unchanged" and the app
// never rejoins gFolders until the host is relaunched. Member
// name/version/icon/color come from the maps injectFoldersIntoGrid
// built from the last raw scan.
static void insertGridAppItem(id appFolder, NSInteger idx) {
    if (!appFolder || !gFolders || gridIndexOfItem(appFolder) >= 0) return;
    if (idx < 0) idx = 0;
    if (idx > (NSInteger)MCount(gFolders)) idx = (NSInteger)MCount(gFolders);
    id nullObj = M(CLS("NSNull"), "null");
    id name = gAppNameMap ? M1(gAppNameMap, "objectForKey:", appFolder) : NULL;
    if (!name || isKind(name, "NSNull")) name = appFolder;
    id ver = gAppVerMap ? M1(gAppVerMap, "objectForKey:", appFolder) : NULL;
    if (!ver || isKind(ver, "NSNull")) ver = nsstr("");
    id icon = gAppIconMap ? M1(gAppIconMap, "objectForKey:", appFolder) : NULL;
    if (!icon) icon = nullObj;
    id custom = gAppCustomMap ? M1(gAppCustomMap, "objectForKey:", appFolder) : NULL;
    if (!custom) custom = nullObj;
    id color = gAppColorMap ? M1(gAppColorMap, "objectForKey:", appFolder) : NULL;
    if (!color) color = nullObj;
    id vals[8] = {appFolder, name, ver, nsstr(""), icon, custom, color,
                  appFolder};
    id *arrays[8] = {&gFolders, &gNames, &gVersions, &gBundleIds,
                     &gIcons, &gCustomIcons, &gColors, &gSigs};
    for (int k = 0; k < 8; k++) {
        id arr = *arrays[k];
        if (!arr || !vals[k]) continue;
        NSUInteger at = (NSUInteger)idx;
        if (at > MCount(arr)) at = MCount(arr);
        if (responds(arr, "insertObject:atIndex:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                arr, S("insertObject:atIndex:"), vals[k], at);
    }
}
static void appendFolderItem(id def) {
    id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
    if (!token || !gFolders || gridIndexOfItem(token) >= 0) return;
    id apps = folderApps(def);
    id nullObj = M(CLS("NSNull"), "null");
    id color = folderBaseColor(def);
    MV1(gFolders, "addObject:", token);
    MV1(gNames, "addObject:", M1(def, "objectForKey:", nsstr("name")));
    MV1(gVersions, "addObject:", folderCountText(MCount(apps)));
    MV1(gBundleIds, "addObject:", nsstr(""));
    MV1(gIcons, "addObject:", nullObj);
    MV1(gCustomIcons, "addObject:", nullObj);
    MV1(gColors, "addObject:", color ? color : nullObj);
    MV1(gSigs, "addObject:", token);
}
static void updateFolderItemData(id def) {
    id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
    NSInteger idx = gridIndexOfItem(token);
    if (idx < 0) { appendFolderItem(def); return; }
    id apps = folderApps(def);
    if (gNames && (NSUInteger)idx < MCount(gNames) &&
        responds(gNames, "replaceObjectAtIndex:withObject:"))
        ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gNames,
            S("replaceObjectAtIndex:withObject:"), (NSUInteger)idx,
            M1(def, "objectForKey:", nsstr("name")));
    if (gVersions && (NSUInteger)idx < MCount(gVersions) &&
        responds(gVersions, "replaceObjectAtIndex:withObject:"))
        ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gVersions,
            S("replaceObjectAtIndex:withObject:"), (NSUInteger)idx,
            folderCountText(MCount(apps)));
    if (gColors && (NSUInteger)idx < MCount(gColors) &&
        responds(gColors, "replaceObjectAtIndex:withObject:")) {
        id color = folderBaseColor(def);
        id nullObj = M(CLS("NSNull"), "null");
        ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gColors,
            S("replaceObjectAtIndex:withObject:"), (NSUInteger)idx,
            color ? color : nullObj);
    }
}
// After a scan assigned the raw app arrays: build member-data maps,
// prune folder members that no longer exist, remove members from
// the grid arrays and append one token item per folder. Page
// assignment (reconcilePagesAfterScan) then positions everything.
static void injectFoldersIntoGrid(void) {
    if (!gFolders) return;
    gKnownAppCount = (NSInteger)MCount(gFolders);
    id *maps[5] = {&gAppNameMap, &gAppVerMap, &gAppIconMap,
                   &gAppCustomMap, &gAppColorMap};
    for (int k = 0; k < 5; k++) {
        if (*maps[k]) MV(*maps[k], "release");
        *maps[k] = retain(M(CLS("NSMutableDictionary"), "dictionary"));
    }
    id nullObj = M(CLS("NSNull"), "null");
    for (NSUInteger i = 0; i < MCount(gFolders); i++) {
        id f = MAt(gFolders, i);
        if (!f) continue;
        id vals[5] = {MAt(gNames, i), MAt(gVersions, i), MAt(gIcons, i),
                      MAt(gCustomIcons, i), MAt(gColors, i)};
        for (int k = 0; k < 5; k++)
            if (*maps[k] && responds(*maps[k], "setObject:forKey:"))
                ((void (*)(id, SEL, id, id))objc_msgSend)(*maps[k],
                    S("setObject:forKey:"), vals[k] ? vals[k] : nullObj, f);
    }
    loadFolderDefs();
    id members = M(CLS("NSMutableArray"), "array");
    BOOL changed = NO;
    for (NSUInteger i = 0; i < MCount(gFolderDefs); i++) {
        id apps = folderApps(MAt(gFolderDefs, i));
        for (NSInteger j = (NSInteger)MCount(apps) - 1; j >= 0; j--) {
            id a = MAt(apps, (NSUInteger)j);
            if (!arrContains(gFolders, a) || arrContains(members, a)) {
                if (responds(apps, "removeObjectAtIndex:"))
                    ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                        apps, S("removeObjectAtIndex:"), (NSUInteger)j);
                changed = YES;
            } else MV1(members, "addObject:", a);
        }
    }
    if (changed) saveFolderDefs();
    for (NSInteger i = (NSInteger)MCount(gFolders) - 1; i >= 0; i--)
        if (arrContains(members, MAt(gFolders, (NSUInteger)i)))
            removeGridItemAtIndex(i);
    for (NSUInteger i = 0; i < MCount(gFolderDefs); i++)
        appendFolderItem(MAt(gFolderDefs, i));
}

// v10/v11: edit-mode + grid-mode persisted in custom.plist under reserved
// keys (folder keys are "*.app", so no collision with custom names).
static void loadEditModeOnce(void) {
    if (gEditLoaded) return;
    gEditLoaded = YES;
    id dict = loadCustomNames();
    id v = dict ? M1(dict, "objectForKey:", nsstr("__editMode__")) : NULL;
    if (v && responds(v, "boolValue")) gEditMode = MB(v, "boolValue");
    id gv = dict ? M1(dict, "objectForKey:", nsstr("__gridMode__")) : NULL;
    if (gv && responds(gv, "boolValue")) gEnabled = MB(gv, "boolValue");
    id fv = dict ? M1(dict, "objectForKey:", nsstr("__folderLongMode__")) : NULL;
    if (fv && responds(fv, "boolValue")) gFolderLongMode = MB(fv, "boolValue");
    id wa = dict ? M1(dict, "objectForKey:", nsstr("__wallAvg__")) : NULL;
    if (wa && MCount(wa) >= 3) {
        id r0 = MAt(wa, 0), g0 = MAt(wa, 1), b0 = MAt(wa, 2);
        if (r0 && g0 && b0 && responds(r0, "doubleValue")) {
            gWallAvgR = ((double (*)(id, SEL))objc_msgSend)(r0, S("doubleValue"));
            gWallAvgG = ((double (*)(id, SEL))objc_msgSend)(g0, S("doubleValue"));
            gWallAvgB = ((double (*)(id, SEL))objc_msgSend)(b0, S("doubleValue"));
            gWallAvgSet = YES;
        }
    }
    id lv = dict ? M1(dict, "objectForKey:", nsstr("__layoutMode__")) : NULL;
    if (lv && responds(lv, "integerValue")) {
        gLayoutMode = ((NSInteger (*)(id, SEL))objc_msgSend)(lv, S("integerValue"));
        // valid values are 0=two, 1=four, 3=three per row;
        // anything else (incl. the removed native-desktop 4)
        // falls back to two per row
        if (gLayoutMode != 0 && gLayoutMode != 1 && gLayoutMode != 3 && gLayoutMode != 4)
            gLayoutMode = 0;
    }
    id wv = dict ? M1(dict, "objectForKey:", nsstr("__wallOn__")) : NULL;
    if (wv && responds(wv, "boolValue")) gWallOn = MB(wv, "boolValue");
    id nv = dict ? M1(dict, "objectForKey:", nsstr("__navMode__")) : NULL;
    if (nv && responds(nv, "boolValue")) gNavMode = MB(nv, "boolValue");
    id ov = dict ? M1(dict, "objectForKey:", nsstr("__orbLongSettings__")) : NULL;
    if (ov && responds(ov, "boolValue")) gOrbLongSettings = MB(ov, "boolValue");
    id pv = dict ? M1(dict, "objectForKey:", nsstr("__privacyMode__")) : NULL;
    if (pv && responds(pv, "boolValue")) gPrivacyMode = MB(pv, "boolValue");
    // One-time restore after the removed desktop builds: they
    // force-migrated prefs to layoutMode 4 (native icons), which
    // no longer exists, so map it back to two-per-row (mode 0)
    // and persist once. The visible switches (simple / edit /
    // folder) are NOT force-changed: they are user-toggleable in
    // settings and may have been set deliberately since; only
    // the unreachable layout value is repaired. savePrefs also
    // drops the stale desktop keys (dock/hidden/bar/orb/minPages
    // and the old migration markers), so docked/hidden apps
    // rejoin the desktop through the normal scan reconcile.
    id prv = dict ? M1(dict, "objectForKey:",
                       nsstr("__preVideoRestoreV1__")) : NULL;
    if (!prv) {
        if (gLayoutMode != 0 && gLayoutMode != 1 && gLayoutMode != 3 && gLayoutMode != 4)
            gLayoutMode = 0;
        savePrefs(); // stamp restore marker + drop stale keys now
    }
}
static void savePrefs(void) {
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    if (!dict) return;
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithBool:") &&
        responds(dict, "setObject:forKey:")) {
        id num = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gEditMode);
        if (num) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), num, nsstr("__editMode__"));
        id gnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gEnabled);
        if (gnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), gnum, nsstr("__gridMode__"));
        id fnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gFolderLongMode);
        if (fnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), fnum, nsstr("__folderLongMode__"));
        id nnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gNavMode);
        if (nnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), nnum, nsstr("__navMode__"));
        id onum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gOrbLongSettings);
        if (onum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), onum, nsstr("__orbLongSettings__"));
        id pnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gPrivacyMode);
        if (pnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), pnum, nsstr("__privacyMode__"));
        id ndnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), YES);
        if (ndnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), ndnum,
            nsstr("__preVideoRestoreV1__"));
        id wnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gWallOn);
        if (wnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), wnum, nsstr("__wallOn__"));
        if (responds(numCls, "numberWithInteger:")) {
            id lnum = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), gLayoutMode);
            if (lnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), lnum, nsstr("__layoutMode__"));
        }
    }
    // bottom-text feature removed: drop the stale key
    MV1(dict, "removeObjectForKey:", nsstr("__bottomText__"));
    // drag switch merged into edit switch: drop the stale key
    MV1(dict, "removeObjectForKey:", nsstr("__dragMode__"));
    // fixed-home setting removed (home is always the first normal
    // screen): drop stale keys
    MV1(dict, "removeObjectForKey:", nsstr("__homePage__"));
    MV1(dict, "removeObjectForKey:", nsstr("__homeSet__"));
    // removed desktop features: drop their stale keys so docked /
    // hidden apps, added empty pages and bar/orb prefs cannot
    // resurrect anything
    {
        const char *stale[11] = {
            "__dockApps__", "__hiddenApps__", "__minPages__",
            "__barOn__", "__orbSize__", "__orbFlash__", "__orbFade__",
            "__orbColor__", "__nativeDesktopV1__",
            "__strataDefaultsV1__", "__strataDesktopV2__"};
        for (int i = 0; i < 11; i++)
            MV1(dict, "removeObjectForKey:", nsstr(stale[i]));
    }
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            dict, S("writeToFile:atomically:"), path, YES);
}
static void ensureSlots(void);
static BOOL restoreSchemeLayout(NSInteger mode);
static BOOL arrContains(id arr, id obj);
static void saveEditMode(void) { savePrefs(); }
// ---- per-scheme layout memory ----
// Each display scheme (2/3/4 per row) remembers its own layout:
// screen assignment (home/sub/privacy), item order and free
// slots incl. gaps and folder positions. Stored in custom.plist
// under __schemeLayouts__ keyed by layout mode ("0"=2, "3"=3,
// "1"=4); __pages__/__privacyApps__/__slots__ stay as the mirror
// of the CURRENT scheme so older builds keep reading a sane
// layout. Legacy data without __schemeLayouts__ migrates by
// snapshotting the mirror as the current scheme's memory.
static id schemeLayoutKey(NSInteger mode) {
    return nsstr(mode == 1 ? "1" : mode == 3 ? "3" : mode == 4 ? "4" : "0");
}
static void ensureSchemeLayouts(void) {
    if (gSchemeLayouts) return;
    id dict = loadCustomNames();
    id saved = dict ? M1(dict, "objectForKey:",
                         nsstr("__schemeLayouts__")) : NULL;
    if (saved && isKind(saved, "NSDictionary") &&
        responds(saved, "mutableCopy"))
        gSchemeLayouts = retain(M(saved, "mutableCopy"));
    if (!gSchemeLayouts)
        gSchemeLayouts = retain(M(CLS("NSMutableDictionary"),
                                  "dictionary"));
}
// Record the live layout as the current scheme's memory
// (in-memory only; saveOrder persists the whole dict).
static void snapshotCurrentSchemeLayout(void) {
    if (gSchemeSwitching || !gPages || !gFolders) return;
    ensureSchemeLayouts();
    ensureSlots();
    if (!gSchemeLayouts ||
        !responds(gSchemeLayouts, "setObject:forKey:")) return;
    NSInteger normalN = (NSInteger)MCount(gPages) - 1;
    if (normalN < 1) normalN = (NSInteger)MCount(gPages);
    id pagesCopy = M(CLS("NSMutableArray"), "array");
    if (!pagesCopy) return;
    for (NSInteger i = 0; i < normalN; i++) {
        id page = MAt(gPages, (NSUInteger)i);
        id pageCopy = (page && responds(page, "copy"))
            ? M(page, "copy") : M(CLS("NSMutableArray"), "array");
        if (pageCopy) MV1(pagesCopy, "addObject:", pageCopy);
    }
    if (MCount(pagesCopy) == 0)
        MV1(pagesCopy, "addObject:", M(CLS("NSMutableArray"), "array"));
    id privCopy = M(CLS("NSMutableArray"), "array");
    if ((NSInteger)MCount(gPages) > normalN) {
        id priv = MAt(gPages, (NSUInteger)normalN);
        if (priv && responds(priv, "copy")) privCopy = M(priv, "copy");
    }
    id slotsCopy = (gSlots && responds(gSlots, "copy"))
        ? M(gSlots, "copy") : M(CLS("NSMutableDictionary"), "dictionary");
    id entry = M(CLS("NSMutableDictionary"), "dictionary");
    if (!entry || !privCopy || !slotsCopy ||
        !responds(entry, "setObject:forKey:")) return;
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        entry, S("setObject:forKey:"), pagesCopy, nsstr("pages"));
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        entry, S("setObject:forKey:"), privCopy, nsstr("privacy"));
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        entry, S("setObject:forKey:"), slotsCopy, nsstr("slots"));
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        gSchemeLayouts, S("setObject:forKey:"), entry,
        schemeLayoutKey(gLayoutMode));
}
// v11.3: persist drag order as folder-name array under __order__
// v11.8: also persist screen assignment under __pages__ (array of
// per-screen folder-name arrays, index 0 = home screen) in the same
// write. __order__ stays the flattened order for older versions.
static void saveOrder(void) {
    if (!gFolders) return;
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    if (!dict || !responds(dict, "setObject:forKey:")) return;
    id copy = responds(gFolders, "copy") ? M(gFolders, "copy") : gFolders;
    if (copy) ((void (*)(id, SEL, id, id))objc_msgSend)(
        dict, S("setObject:forKey:"), copy, nsstr("__order__"));
    if (gPages) {
        // Last page in memory is always the privacy screen; it is
        // persisted separately so normal-page cleanup can never
        // drop it and it never leaks into the normal assignment.
        NSInteger normalN = (NSInteger)MCount(gPages) - 1;
        if (normalN < 1) normalN = (NSInteger)MCount(gPages);
        id pagesCopy = M(CLS("NSMutableArray"), "array");
        if (pagesCopy) {
            for (NSInteger i = 0; i < normalN; i++) {
                id page = MAt(gPages, i);
                id pageCopy = (page && responds(page, "copy"))
                    ? M(page, "copy") : M(CLS("NSMutableArray"), "array");
                if (pageCopy) MV1(pagesCopy, "addObject:", pageCopy);
            }
            if (MCount(pagesCopy) == 0)
                MV1(pagesCopy, "addObject:", M(CLS("NSMutableArray"), "array"));
            ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), pagesCopy, nsstr("__pages__"));
        }
        if ((NSInteger)MCount(gPages) > normalN) {
            id priv = MAt(gPages, (NSUInteger)normalN);
            id privCopy = (priv && responds(priv, "copy"))
                ? M(priv, "copy") : M(CLS("NSMutableArray"), "array");
            if (privCopy) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), privCopy,
                nsstr("__privacyApps__"));
        }
    }
    // free positions: prune slots of apps no longer on the grid
    ensureSlots();
    if (gSlots) {
        id keys = M(gSlots, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            if (k && !arrContains(gFolders, k))
                MV1(gSlots, "removeObjectForKey:", k);
        }
        id slotsCopy = responds(gSlots, "copy") ? M(gSlots, "copy") : gSlots;
        if (slotsCopy) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), slotsCopy, nsstr("__slots__"));
        if (gSlotsMode == 0 || gSlotsMode == 1 || gSlotsMode == 3) {
            id sm = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                CLS("NSNumber"), S("numberWithInteger:"), gSlotsMode);
            if (sm) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), sm, nsstr("__slotsMode__"));
        }
    }
    // per-scheme memory: refresh the current scheme's entry from
    // the live layout and persist every scheme's memory together
    snapshotCurrentSchemeLayout();
    if (gSchemeLayouts) {
        id layoutsCopy = responds(gSchemeLayouts, "copy")
            ? M(gSchemeLayouts, "copy") : gSchemeLayouts;
        if (layoutsCopy) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), layoutsCopy,
            nsstr("__schemeLayouts__"));
    }
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            dict, S("writeToFile:atomically:"), path, YES);
}

// ---- v11.8 screen assignment helpers ----
// Invariant: gFolders (and the parallel name/version/icon/color
// arrays) is exactly gPages flattened in order, so an app's global
// index is contiguous per screen. No per-screen count limit: a
// screen's items just extend its vertical scroll content.
static BOOL arrContains(id arr, id obj) {
    return arr && obj && responds(arr, "containsObject:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(arr, S("containsObject:"), obj);
}
static NSInteger realPageCount(void) {
    NSInteger n = gPages ? (NSInteger)MCount(gPages) : 1;
    return n < 1 ? 1 : n;
}
// Main/sub screens + one privacy screen: in memory gPages stays
// [home, sub..., privacy] (persisted form unchanged), but DISPLAY
// order puts the privacy screen FIRST, before the home screen:
// [privacy, home, sub...]. Home is always the first normal screen
// (no fixed-home setting). Privacy-space ON hides the privacy
// screen from paging entirely (not built, not swipeable, its apps
// appear nowhere on the App page). gCurrentPage and drag page
// indices are DISPLAY indices; convert with the helpers below
// before touching gPages.
static NSInteger privacyPageIndex(void) {
    NSInteger n = realPageCount() - 1;
    return n < 0 ? 0 : n;
}
static NSInteger normalPageCount(void) {
    NSInteger n = realPageCount() - 1;
    return n < 1 ? 1 : n;
}
static NSInteger displayPageCount(void) {
    loadEditModeOnce();
    return normalPageCount() + (gPrivacyMode ? 0 : 1);
}
static NSInteger homeDisplayPage(void) {
    loadEditModeOnce();
    return gPrivacyMode ? 0 : 1; // privacy first, then home
}
static NSInteger realForDisplayPage(NSInteger pg) {
    loadEditModeOnce();
    if (gPrivacyMode) return pg;
    if (pg <= 0) return privacyPageIndex();
    return pg - 1;
}
static NSInteger displayForRealPage(NSInteger pg) {
    loadEditModeOnce();
    if (gPrivacyMode) return pg;
    if (pg == privacyPageIndex()) return 0;
    return pg + 1;
}
static BOOL isPrivacyToken(id token) {
    if (!token || !gPages) return NO;
    id page = MAt(gPages, (NSUInteger)privacyPageIndex());
    return arrContains(page, token);
}
// Drop empty normal sub-screens (home and privacy always stay);
// keep the current display page pointing at the same screen.
static void cleanupEmptyNormalPages(void) {
    if (!gPages) return;
    for (NSInteger i = normalPageCount() - 1; i >= 1; i--) {
        if (pageItemCount(i) == 0 &&
            responds(gPages, "removeObjectAtIndex:")) {
            NSInteger disp = displayForRealPage(i);
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                gPages, S("removeObjectAtIndex:"), (NSUInteger)i);
            if (disp < gCurrentPage) gCurrentPage--;
        }
    }
    if (gCurrentPage > displayPageCount() - 1)
        gCurrentPage = displayPageCount() - 1;
    if (gCurrentPage < 0) gCurrentPage = 0;
}
// During a drag an extra provisional empty normal screen may exist
// (created by dwelling at the right edge of the last display
// screen); its display index is displayPageCount() (appended).
static NSInteger effectivePageCount(void) {
    return displayPageCount() + ((gDragging && gDragProvisional) ? 1 : 0);
}
static NSInteger pageItemCount(NSInteger pg) {
    if (!gPages || pg < 0 || pg >= (NSInteger)MCount(gPages)) return 0;
    return (NSInteger)MCount(MAt(gPages, (NSUInteger)pg));
}
// Global flattened index -> (page, pos in page). Returns NO if absent.
static BOOL pagePosForIndex(NSInteger idx, NSInteger *pgOut, NSInteger *posOut) {
    if (idx < 0) return NO;
    NSInteger base = 0;
    for (NSInteger pg = 0; pg < realPageCount(); pg++) {
        NSInteger n = pageItemCount(pg);
        if (idx < base + n) {
            if (pgOut) *pgOut = pg;
            if (posOut) *posOut = idx - base;
            return YES;
        }
        base += n;
    }
    return NO;
}

// ---- free positions: each item keeps its own row:col slot on its
// screen; gaps stay empty, nothing auto-compacts upward. Row may
// be -1 so a card can sit at the very top of the page, above the
// usual first row (no top restriction). Encoded slot for layout
// math: (row+16)*16+col.
static void ensureSlots(void) {
    if (gSlots) return;
    id dict = loadCustomNames();
    id saved = dict ? M1(dict, "objectForKey:", nsstr("__slots__")) : NULL;
    if (saved && isKind(saved, "NSDictionary") &&
        responds(saved, "mutableCopy"))
        gSlots = retain(M(saved, "mutableCopy"));
    if (!gSlots) gSlots = retain(M(CLS("NSMutableDictionary"), "dictionary"));
    id mv = dict ? M1(dict, "objectForKey:", nsstr("__slotsMode__")) : NULL;
    if (mv && responds(mv, "integerValue")) {
        NSInteger m = ((NSInteger (*)(id, SEL))objc_msgSend)(
            mv, S("integerValue"));
        if (m == 0 || m == 1 || m == 3) gSlotsMode = m;
    }
}
static NSInteger slotEncode(NSInteger row, NSInteger col) {
    return (row + 16) * 16 + col;
}
static BOOL explicitSlot(id token, NSInteger *rowOut, NSInteger *colOut) {
    ensureSlots();
    if (!token || !gSlots) return NO;
    id v = M1(gSlots, "objectForKey:", token);
    if (!v || !isKind(v, "NSString") || !responds(v, "UTF8String"))
        return NO;
    const char *cs = ((const char *(*)(id, SEL))objc_msgSend)(
        v, S("UTF8String"));
    if (!cs) return NO;
    long r = 0, c = 0; BOOL neg = NO, any = NO;
    const char *q = cs;
    if (*q == '-') { neg = YES; q++; }
    for (; *q >= '0' && *q <= '9'; q++) { r = r * 10 + (*q - '0'); any = YES; }
    if (!any || *q != ':') return NO;
    if (neg) r = -r;
    q++; any = NO;
    for (; *q >= '0' && *q <= '9'; q++) { c = c * 10 + (*q - '0'); any = YES; }
    if (!any || *q) return NO;
    if (r < -1 || r > 500 || c < 0 || c > 15) return NO;
    if (rowOut) *rowOut = r;
    if (colOut) *colOut = c;
    return YES;
}
static void setSlot(id token, NSInteger row, NSInteger col) {
    ensureSlots();
    if (!token || !gSlots || !responds(gSlots, "setObject:forKey:"))
        return;
    char buf[32]; int bi = 0;
    long vals[2] = {row, col};
    for (int k = 0; k < 2; k++) {
        long v = vals[k];
        if (k) buf[bi++] = ':';
        if (v < 0) { buf[bi++] = '-'; v = -v; }
        char tmp[16]; int ti = 0;
        if (v == 0) tmp[ti++] = '0';
        while (v > 0) { tmp[ti++] = (char)('0' + v % 10); v /= 10; }
        while (ti > 0) buf[bi++] = tmp[--ti];
    }
    buf[bi] = 0;
    ((void (*)(id, SEL, id, id))objc_msgSend)(
        gSlots, S("setObject:forKey:"), nsstr(buf), token);
}
static void removeSlot(id token) {
    ensureSlots();
    if (token && gSlots) MV1(gSlots, "removeObjectForKey:", token);
}
// Effective encoded slots for one screen, parallel to its items.
// Explicit slots win (col clamped to the current column count);
// items without one (new installs) append after the last occupied
// slot in row-major order, never filling a gap the user left.
static id pageSlots(NSInteger pg, NSInteger cols) {
    id out = M(CLS("NSMutableArray"), "array");
    if (!out) return NULL;
    if (cols < 1) cols = 1;
    NSInteger n = pageItemCount(pg);
    id page = (gPages && pg >= 0 && pg < (NSInteger)MCount(gPages))
                  ? MAt(gPages, (NSUInteger)pg) : NULL;
    id numCls = CLS("NSNumber");
    NSInteger maxEnc = -1;
    for (NSInteger j = 0; j < n; j++) {
        NSInteger r, c, enc = -1;
        id token = page ? MAt(page, (NSUInteger)j) : NULL;
        if (explicitSlot(token, &r, &c)) {
            if (c > cols - 1) c = cols - 1;
            if (c < 0) c = 0;
            enc = slotEncode(r, c);
        }
        MV1(out, "addObject:",
            ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), enc));
        if (enc > maxEnc) maxEnc = enc;
    }
    // duplicates (e.g. col clamp after a scheme change): later
    // items fall back to append, first one keeps the slot
    for (NSInteger j = 0; j < n; j++) {
        NSInteger enc = ((NSInteger (*)(id, SEL))objc_msgSend)(
            MAt(out, (NSUInteger)j), S("integerValue"));
        if (enc < 0) continue;
        for (NSInteger k = 0; k < j; k++) {
            NSInteger other = ((NSInteger (*)(id, SEL))objc_msgSend)(
                MAt(out, (NSUInteger)k), S("integerValue"));
            if (other == enc) {
                if (responds(out, "replaceObjectAtIndex:withObject:"))
                    ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(out,
                        S("replaceObjectAtIndex:withObject:"), (NSUInteger)j,
                        ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                            numCls, S("numberWithInteger:"), -1));
                break;
            }
        }
    }
    // append unassigned after the last occupied slot
    NSInteger nextRow = 0, nextCol = 0;
    if (maxEnc >= 0) {
        nextRow = maxEnc / 16 - 16;
        nextCol = maxEnc % 16 + 1;
        if (nextCol >= cols) { nextCol = 0; nextRow++; }
    }
    for (NSInteger j = 0; j < n; j++) {
        NSInteger enc = ((NSInteger (*)(id, SEL))objc_msgSend)(
            MAt(out, (NSUInteger)j), S("integerValue"));
        if (enc >= 0) continue;
        enc = slotEncode(nextRow, nextCol);
        if (responds(out, "replaceObjectAtIndex:withObject:"))
            ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(out,
                S("replaceObjectAtIndex:withObject:"), (NSUInteger)j,
                ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), enc));
        nextCol++;
        if (nextCol >= cols) { nextCol = 0; nextRow++; }
    }
    return out;
}
static NSInteger pageMaxRow(NSInteger pg, NSInteger cols) {
    id slots = pageSlots(pg, cols);
    NSInteger maxRow = -1;
    for (NSUInteger j = 0; j < MCount(slots); j++) {
        NSInteger enc = ((NSInteger (*)(id, SEL))objc_msgSend)(
            MAt(slots, j), S("integerValue"));
        NSInteger r = enc / 16 - 16;
        if (r > maxRow) maxRow = r;
    }
    return maxRow;
}
static NSInteger colsForLayoutMode(NSInteger mode) {
    return mode == 3 ? 3 : (mode == 1 || mode == 4) ? 4 : 2;
}
// Scheme change (2 -> 3/4 etc.): free-position slots were saved
// under the old column count, so keeping them leaves every card
// in the old 2-wide columns with the new columns empty -- icons
// never auto-align to the new scheme. Reflow each screen in its
// current visual order (old slot row-major) into the new column
// count, compact from the top-left. Within one scheme, free
// gaps are untouched.
static void compactSlotsForLayoutMode(NSInteger newMode) {
    ensureSlots();
    NSInteger newCols = colsForLayoutMode(newMode);
    NSInteger oldCols = colsForLayoutMode(
        gSlotsMode >= 0 ? gSlotsMode : gLayoutMode);
    if (!gPages) { gSlotsMode = newMode; return; }
    // No explicit slots anywhere: build already lays out row-major
    // in the new scheme; nothing to reflow or materialize.
    BOOL anyExplicit = NO;
    for (NSInteger pg = 0; pg < realPageCount() && !anyExplicit; pg++) {
        id page = MAt(gPages, (NSUInteger)pg);
        for (NSInteger j = 0; j < pageItemCount(pg); j++) {
            NSInteger r, c;
            if (explicitSlot(MAt(page, (NSUInteger)j), &r, &c)) {
                anyExplicit = YES; break;
            }
        }
    }
    if (!anyExplicit) { gSlotsMode = newMode; return; }
    for (NSInteger pg = 0; pg < realPageCount(); pg++) {
        id page = MAt(gPages, (NSUInteger)pg);
        NSInteger n = pageItemCount(pg);
        if (n <= 0) continue;
        id slots = pageSlots(pg, oldCols);
        NSInteger encs[n > 0 ? n : 1];
        NSInteger order[n > 0 ? n : 1];
        for (NSInteger j = 0; j < n; j++) {
            encs[j] = (slots && j < (NSInteger)MCount(slots))
                ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                      MAt(slots, (NSUInteger)j), S("integerValue"))
                : slotEncode(j / oldCols, j % oldCols);
            order[j] = j;
        }
        // stable insertion sort by old encoded slot (visual order)
        for (NSInteger a = 1; a < n; a++) {
            NSInteger key = order[a], b = a - 1;
            while (b >= 0 && encs[order[b]] > encs[key]) {
                order[b + 1] = order[b]; b--;
            }
            order[b + 1] = key;
        }
        for (NSInteger pos = 0; pos < n; pos++)
            setSlot(MAt(page, (NSUInteger)order[pos]),
                    pos / newCols, pos % newCols);
    }
    gSlotsMode = newMode;
}
// First build / scheme persisted by an older build: if the saved
// slots belong to another scheme, reflow once so 3/4 (or back to
// 2) auto-aligns instead of keeping the old column count.
// Legacy slots have no __slotsMode__: infer from the widest
// explicit column (only left-2-columns filled in 3/4 = stale
// 2-per-row slots; a column beyond the scheme = stale wider).
static void ensureSlotsAlignedForLayoutMode(void) {
    if (!gPages) return;
    ensureSlots();
    if (gSlotsMode == gLayoutMode) return;
    if (gSlotsMode >= 0) { // known other scheme
        // Mirror belongs to another scheme (e.g. layout changed
        // by an older build): prefer this scheme's remembered
        // layout over reflowing the other scheme's positions.
        if (!restoreSchemeLayout(gLayoutMode))
            compactSlotsForLayoutMode(gLayoutMode);
        saveOrder();
        return;
    }
    NSInteger explicitCount = 0, maxCol = -1;
    for (NSInteger pg = 0; pg < realPageCount(); pg++) {
        id page = MAt(gPages, (NSUInteger)pg);
        for (NSInteger j = 0; j < pageItemCount(pg); j++) {
            NSInteger r, c;
            if (explicitSlot(MAt(page, (NSUInteger)j), &r, &c)) {
                explicitCount++;
                if (c > maxCol) maxCol = c;
            }
        }
    }
    if (explicitCount == 0) { gSlotsMode = gLayoutMode; return; }
    NSInteger cols = colsForLayoutMode(gLayoutMode);
    BOOL stale = (maxCol >= cols) ||
                 (gLayoutMode != 0 && maxCol <= 1 && explicitCount > 2);
    if (stale) {
        // visual order under the scheme the slots came from
        gSlotsMode = (maxCol >= cols) ? (maxCol >= 3 ? 1 : 3) : 0;
        compactSlotsForLayoutMode(gLayoutMode);
    } else {
        gSlotsMode = gLayoutMode; // plausibly made in this scheme
    }
    saveOrder(); // persist __slotsMode__ (+ reflowed slots)
}
// Freeze every item's current effective slot as explicit, so the
// first free drag leaves a real gap instead of others sliding up.
static void materializeSlots(NSInteger cols) {
    if (!gPages) return;
    gSlotsMode = gLayoutMode; // slots now belong to this scheme
    for (NSInteger pg = 0; pg < realPageCount(); pg++) {
        id page = MAt(gPages, (NSUInteger)pg);
        id slots = pageSlots(pg, cols);
        for (NSInteger j = 0; j < pageItemCount(pg) &&
             j < (NSInteger)MCount(slots); j++) {
            NSInteger enc = ((NSInteger (*)(id, SEL))objc_msgSend)(
                MAt(slots, (NSUInteger)j), S("integerValue"));
            setSlot(MAt(page, (NSUInteger)j), enc / 16 - 16, enc % 16);
        }
    }
}

// Normalize a saved/in-memory assignment against the apps that
// actually exist: drop uninstalled/duplicate entries, append apps
// not assigned anywhere (new installs) to the END OF THE FIXED
// HOME screen (user-chosen page, default first), drop empty sub-screens, always keep the home screen.
// Returns a new retained NSMutableArray of NSMutableArrays.
static id normalizePages(id input, id existing, BOOL *changedOut) {
    BOOL changed = NO;
    id out = retain(M(CLS("NSMutableArray"), "array"));
    id seen = M(CLS("NSMutableArray"), "array");
    if (input && isKind(input, "NSArray")) {
        for (NSUInteger i = 0; i < MCount(input); i++) {
            id page = MAt(input, i);
            id filtered = M(CLS("NSMutableArray"), "array");
            if (page && isKind(page, "NSArray")) {
                for (NSUInteger j = 0; j < MCount(page); j++) {
                    id f = MAt(page, j);
                    if (f && isKind(f, "NSString") && arrContains(existing, f) &&
                        !arrContains(seen, f)) {
                        MV1(filtered, "addObject:", f);
                        MV1(seen, "addObject:", f);
                    } else changed = YES; // uninstalled / duplicate / junk
                }
            } else changed = YES;
            if (filtered) MV1(out, "addObject:", filtered);
        }
    }
    if (MCount(out) == 0) {
        MV1(out, "addObject:", M(CLS("NSMutableArray"), "array"));
        changed = YES;
    }
    // unassigned (new) apps -> first screen end, in scan order;
    // the user drags them wherever they want (no fixed home)
    id home = MAt(out, 0);
    for (NSUInteger i = 0; i < MCount(existing); i++) {
        id f = MAt(existing, i);
        if (f && !arrContains(seen, f)) {
            MV1(home, "addObject:", f);
            MV1(seen, "addObject:", f);
            changed = YES;
        }
    }
    // empty sub-screens disappear; home screen always stays
    for (NSInteger i = (NSInteger)MCount(out) - 1; i >= 1; i--) {
        if (MCount(MAt(out, (NSUInteger)i)) == 0 &&
            responds(out, "removeObjectAtIndex:")) {
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                out, S("removeObjectAtIndex:"), (NSUInteger)i);
            changed = YES;
        }
    }
    if (changedOut) *changedOut = changed;
    return out;
}
// Reorder the parallel app arrays to match gPages flattened.
static void reorderArraysToPages(void) {
    if (!gPages || !gFolders) return;
    NSUInteger count = MCount(gFolders);
    id orderIdx = M(CLS("NSMutableArray"), "array"); // NSNumber old idx
    id numCls = CLS("NSNumber");
    if (!orderIdx || !numCls || !responds(numCls, "numberWithInteger:"))
        return;
    BOOL identity = YES;
    NSUInteger expect = 0;
    for (NSUInteger pg = 0; pg < MCount(gPages); pg++) {
        id page = MAt(gPages, pg);
        for (NSUInteger j = 0; j < MCount(page); j++) {
            id f = MAt(page, j);
            NSInteger found = -1;
            for (NSUInteger i = 0; i < count; i++) {
                id a = MAt(gFolders, i);
                if (a == f || (a && responds(a, "isEqual:") &&
                    ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqual:"), f))) {
                    found = (NSInteger)i; break;
                }
            }
            if (found < 0) return; // inconsistent; leave arrays alone
            if ((NSUInteger)found != expect) identity = NO;
            expect++;
            MV1(orderIdx, "addObject:",
                ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), found));
        }
    }
    if (expect != count || identity) return;
    id *arrays[8] = {&gFolders, &gNames, &gVersions, &gBundleIds,
                     &gIcons, &gCustomIcons, &gColors, &gSigs};
    for (int k = 0; k < 8; k++) {
        id old = *arrays[k];
        if (!old || MCount(old) != count) continue;
        id fresh = retain(M(CLS("NSMutableArray"), "array"));
        if (!fresh) continue;
        for (NSUInteger i = 0; i < MCount(orderIdx); i++) {
            id num = MAt(orderIdx, i);
            NSInteger oi = ((NSInteger (*)(id, SEL))objc_msgSend)(
                num, S("integerValue"));
            id obj = MAt(old, (NSUInteger)oi);
            if (obj) MV1(fresh, "addObject:", obj);
        }
        if (MCount(fresh) == count) {
            MV(old, "release");
            *arrays[k] = fresh;
        } else MV(fresh, "release");
    }
}
// Restore a scheme's remembered layout (screen assignment, order,
// free slots incl. gaps). Returns NO when the scheme has no
// memory yet -- the caller then generates one by reflowing the
// current visual order (first switch to that scheme). Apps
// installed since the memory was saved are appended to the home
// screen end (no explicit slot: pageSlots appends them after the
// last occupied slot, gaps untouched); uninstalled apps and
// deleted folders are dropped from pages and slots.
static BOOL restoreSchemeLayout(NSInteger mode) {
    if (!gFolders) return NO;
    ensureSchemeLayouts();
    if (!gSchemeLayouts) return NO;
    id entry = M1(gSchemeLayouts, "objectForKey:",
                  schemeLayoutKey(mode));
    if (!entry || !isKind(entry, "NSDictionary")) return NO;
    id savedPages = M1(entry, "objectForKey:", nsstr("pages"));
    if (!savedPages || !isKind(savedPages, "NSArray")) return NO;
    id savedPriv = M1(entry, "objectForKey:", nsstr("privacy"));
    id savedSlots = M1(entry, "objectForKey:", nsstr("slots"));
    id privPage = M(CLS("NSMutableArray"), "array");
    id normalExisting = M(CLS("NSMutableArray"), "array");
    if (!privPage || !normalExisting) return NO;
    if (savedPriv && isKind(savedPriv, "NSArray")) {
        for (NSUInteger i = 0; i < MCount(savedPriv); i++) {
            id f = MAt(savedPriv, i);
            if (f && isKind(f, "NSString") && arrContains(gFolders, f) &&
                !arrContains(privPage, f))
                MV1(privPage, "addObject:", f);
        }
    }
    for (NSUInteger i = 0; i < MCount(gFolders); i++) {
        id f = MAt(gFolders, i);
        if (f && !arrContains(privPage, f))
            MV1(normalExisting, "addObject:", f);
    }
    BOOL changed = NO;
    id pages = normalizePages(savedPages, normalExisting, &changed);
    if (!pages) return NO;
    MV1(pages, "addObject:", privPage); // privacy last, as always
    if (gPages) MV(gPages, "release");
    gPages = pages;
    reorderArraysToPages();
    // slots: remembered positions verbatim, minus gone items
    ensureSlots();
    if (gSlots) MV(gSlots, "release");
    gSlots = NULL;
    if (savedSlots && isKind(savedSlots, "NSDictionary") &&
        responds(savedSlots, "mutableCopy"))
        gSlots = retain(M(savedSlots, "mutableCopy"));
    if (!gSlots)
        gSlots = retain(M(CLS("NSMutableDictionary"), "dictionary"));
    if (gSlots) {
        id keys = M(gSlots, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            if (k && !arrContains(gFolders, k))
                MV1(gSlots, "removeObjectForKey:", k);
        }
    }
    gSlotsMode = mode;
    if (gCurrentPage > displayPageCount() - 1)
        gCurrentPage = displayPageCount() - 1;
    if (gCurrentPage < 0) gCurrentPage = 0;
    return YES;
}
// After a scan: load __pages__ (or migrate: no __pages__ yet means
// everything on the home screen in __order__ sequence, which is the
// scan order), clean it up, flatten, and persist if anything changed
// (migration, new app placed home, uninstalled record removed,
// empty sub-screen dropped).
static void reconcilePagesAfterScan(void) {
    if (!gFolders) return;
    id dict = loadCustomNames();
    id saved = dict ? M1(dict, "objectForKey:", nsstr("__pages__")) : NULL;
    id savedPriv = dict ? M1(dict, "objectForKey:",
                             nsstr("__privacyApps__")) : NULL;
    // Privacy-screen items are kept out of the normal assignment:
    // filter them first, normalize the rest, append privacy last.
    id privPage = M(CLS("NSMutableArray"), "array");
    id normalExisting = M(CLS("NSMutableArray"), "array");
    if (savedPriv && isKind(savedPriv, "NSArray")) {
        for (NSUInteger i = 0; i < MCount(savedPriv); i++) {
            id f = MAt(savedPriv, i);
            if (f && isKind(f, "NSString") && arrContains(gFolders, f) &&
                !arrContains(privPage, f))
                MV1(privPage, "addObject:", f);
        }
    }
    for (NSUInteger i = 0; i < MCount(gFolders); i++) {
        id f = MAt(gFolders, i);
        if (f && !arrContains(privPage, f))
            MV1(normalExisting, "addObject:", f);
    }
    BOOL changed = NO;
    id pages;
    if (saved && isKind(saved, "NSArray")) {
        pages = normalizePages(saved, normalExisting, &changed);
    } else {
        // migration: all normal apps home, original order
        pages = retain(M(CLS("NSMutableArray"), "array"));
        id home = M(CLS("NSMutableArray"), "array");
        for (NSUInteger i = 0; i < MCount(normalExisting); i++)
            MV1(home, "addObject:", MAt(normalExisting, i));
        if (home) MV1(pages, "addObject:", home);
        changed = YES;
    }
    if (!privPage) privPage = M(CLS("NSMutableArray"), "array");
    if (privPage) MV1(pages, "addObject:", privPage); // privacy last
    if (gPages) MV(gPages, "release");
    gPages = pages;
    // flattened order may differ from scan (__order__) order when a
    // new app joined the home screen ahead of sub-screen apps
    NSUInteger flat = 0;
    BOOL flatSame = YES;
    for (NSUInteger pg = 0; pg < MCount(gPages) && flatSame; pg++) {
        id page = MAt(gPages, pg);
        for (NSUInteger j = 0; j < MCount(page); j++, flat++) {
            id a = flat < MCount(gFolders) ? MAt(gFolders, flat) : NULL;
            id b = MAt(page, j);
            if (!(a == b || (a && responds(a, "isEqual:") &&
                  ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqual:"), b))))
                flatSame = NO;
        }
    }
    if (!flatSame) changed = YES;
    reorderArraysToPages();
    if (changed) saveOrder(); // writes __order__ + cleaned __pages__
}
static double nowSeconds(void) {
    id cls = CLS("NSDate");
    if (cls && responds(cls, "timeIntervalSinceReferenceDate"))
        return ((double (*)(id, SEL))objc_msgSend)(
            cls, S("timeIntervalSinceReferenceDate"));
    return 0;
}
static id customIconPath(id folder) {
    id dir = customDirPath();
    if (!dir || !folder) return NULL;
    id icons = M1(dir, "stringByAppendingPathComponent:", nsstr("icons"));
    id file = M1(folder, "stringByAppendingString:", nsstr(".png"));
    return (icons && file) ? M1(icons, "stringByAppendingPathComponent:", file) : NULL;
}
static id wallpaperPath(void) {
    id dir = customDirPath();
    return dir ? M1(dir, "stringByAppendingPathComponent:", nsstr("wallpaper.png")) : NULL;
}
static BOOL fileExists(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    return fm && path && responds(fm, "fileExistsAtPath:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(fm, S("fileExistsAtPath:"), path);
}
static BOOL saveImagePNG(id image, id path) {
    if (!image || !path) return NO;
    ensureCustomDir();
    id data = NULL;
    // UIImagePNGRepresentation via dlsym (UIKit not linked)
    void *fn = dlsym((void *)-2, "UIImagePNGRepresentation");
    if (fn) data = ((id (*)(id))fn)(image);
    if (!data && responds(image, "pngData")) data = M(image, "pngData");
    if (!data || !responds(data, "writeToFile:atomically:")) return NO;
    return ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
        data, S("writeToFile:atomically:"), path, YES);
}
static id loadImageAt(id path) {
    id cls = CLS("UIImage");
    if (!cls || !path || !fileExists(path)) return NULL;
    return responds(cls, "imageWithContentsOfFile:")
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("imageWithContentsOfFile:"), path)
        : NULL;
}
// Lazy variant for the cold-start cache load: imageWithContentsOfFile:
// does not decode the PNG (decode happens in the render pipeline for
// the icons actually on screen), and skipping the fileExists stat
// halves the per-icon syscalls on the first-frame path. Returns nil
// for a missing file, same as loadImageAt.
static id loadImageLazy(id path) {
    id cls = CLS("UIImage");
    if (!cls || !path) return NULL;
    return responds(cls, "imageWithContentsOfFile:")
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("imageWithContentsOfFile:"), path)
        : NULL;
}
static id dirEntries(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (!fm || !path || !responds(fm, "contentsOfDirectoryAtPath:error:")) return NULL;
    return ((id (*)(id, SEL, id, id *))objc_msgSend)(
        fm, S("contentsOfDirectoryAtPath:error:"), path, NULL);
}

// Checked once at install time only.
static BOOL isHost(void) {
    id entries = dirEntries(appsDirPath());
    for (NSUInteger i = 0; i < MCount(entries); i++)
        if (hasSuffix(MAt(entries, i), ".app")) return YES;
    return NO;
}


// ---- dynamic card color: average color of icon via 1x1 bitmap ----
typedef void *CGContextRef_;
typedef void *CGColorSpaceRef_;
typedef void *CGImageRef_;
static id averageColorOfImage(id image) {
    if (!image || !responds(image, "CGImage")) return NULL;
    CGImageRef_ cg = ((CGImageRef_ (*)(id, SEL))objc_msgSend)(image, S("CGImage"));
    if (!cg) return NULL;
    void *csFn = dlsym((void *)-2, "CGColorSpaceCreateDeviceRGB");
    void *ctxFn = dlsym((void *)-2, "CGBitmapContextCreate");
    void *drawFn = dlsym((void *)-2, "CGContextDrawImage");
    void *ctxRel = dlsym((void *)-2, "CGContextRelease");
    void *csRel = dlsym((void *)-2, "CGColorSpaceRelease");
    if (!csFn || !ctxFn || !drawFn) return NULL;
    unsigned char px[4] = {0, 0, 0, 0};
    CGColorSpaceRef_ cs = ((CGColorSpaceRef_ (*)(void))csFn)();
    if (!cs) return NULL;
    // kCGImageAlphaPremultipliedLast = 1
    CGContextRef_ ctx = ((CGContextRef_ (*)(void *, unsigned long, unsigned long,
        unsigned long, unsigned long, CGColorSpaceRef_, unsigned int))ctxFn)(
        px, 1, 1, 8, 4, cs, 1);
    if (!ctx) { if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs); return NULL; }
    ((void (*)(CGContextRef_, CGRect, CGImageRef_))drawFn)(
        ctx, rectMake(0, 0, 1, 1), cg);
    if (ctxRel) ((void (*)(CGContextRef_))ctxRel)(ctx);
    if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs);
    if (px[3] == 0) return NULL;
    CGFloat a = px[3] / 255.0;
    CGFloat r = (px[0] / 255.0) / a, g = (px[1] / 255.0) / a, b = (px[2] / 255.0) / a;
    if (r > 1) r = 1; if (g > 1) g = 1; if (b > 1) b = 1;
    id colorCls = CLS("UIColor");
    if (!colorCls || !responds(colorCls, "colorWithRed:green:blue:alpha:")) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        colorCls, S("colorWithRed:green:blue:alpha:"), r, g, b, 1.0);
}
// v11.5: wallpaper average color cached in custom.plist so the very
// first cold-start frame can be painted wallpaper-colored before the
// image itself is decoded/rendered (was: black flash).
static void saveWallAvg(id image) {
    id avg = image ? averageColorOfImage(image) : NULL;
    if (!avg || !responds(avg, "getRed:green:blue:alpha:")) return;
    CGFloat r = 0, g = 0, b = 0, a = 1;
    if (!((BOOL (*)(id, SEL, CGFloat *, CGFloat *, CGFloat *, CGFloat *))objc_msgSend)(
            avg, S("getRed:green:blue:alpha:"), &r, &g, &b, &a)) return;
    gWallAvgR = r; gWallAvgG = g; gWallAvgB = b; gWallAvgSet = YES;
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    id numCls = CLS("NSNumber");
    id arr = M(CLS("NSMutableArray"), "array");
    if (!dict || !numCls || !arr || !responds(numCls, "numberWithDouble:") ||
        !responds(dict, "setObject:forKey:")) return;
    MV1(arr, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), r));
    MV1(arr, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), g));
    MV1(arr, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), b));
    ((void (*)(id, SEL, id, id))objc_msgSend)(dict, S("setObject:forKey:"), arr, nsstr("__wallAvg__"));
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(dict, S("writeToFile:atomically:"), path, YES);
}
static void clearWallAvg(void) {
    gWallAvgSet = NO;
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    if (!dict) return;
    MV1(dict, "removeObjectForKey:", nsstr("__wallAvg__"));
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(dict, S("writeToFile:atomically:"), path, YES);
}
// First-frame placeholder (v11.18): the wallpaper average color
// exactly as cached, so cold start enters straight into the
// wallpaper tone and the wallpaper image swaps in seamlessly --
// no white frame, no black frame. No wallpaper (or average not
// cached yet): system light color in both modes. The old dark
// placeholder (0.13 gray, and systemBackgroundColor which is
// black in dark mode) painted on the host view / overlay was
// the cold-start black flash.
static id placeholderColor(BOOL dark) {
    id cls = CLS("UIColor");
    if (!cls) return NULL;
    if (gWallOn && gWallAvgSet && responds(cls, "colorWithRed:green:blue:alpha:"))
        return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
            cls, S("colorWithRed:green:blue:alpha:"),
            gWallAvgR, gWallAvgG, gWallAvgB, 1.0);
    // Wallpaper off / none: auto by mode, near-opaque so the
    // native page never shows through (screenshot bug: dark
    // alpha .14 let the original list bleed through the cards).
    // Dark: translucent-black tone; light: pale off-white.
    if (responds(cls, "colorWithRed:green:blue:alpha:"))
        return dark
            ? ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                cls, S("colorWithRed:green:blue:alpha:"),
                0.04, 0.04, 0.05, 1.0)
            : ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                cls, S("colorWithRed:green:blue:alpha:"),
                0.93, 0.94, 0.96, 1.0);
    return M(cls, "whiteColor");
}
// No text shadow: readability comes from darker/full-strength text.
// Clear explicitly so a reused label cannot keep an old shadow.
static void applyTextShadow(id label, BOOL lightText) {
    (void)lightText;
    if (!label) return;
    if (responds(label, "setShadowColor:"))
        MV1(label, "setShadowColor:", NULL);
    if (responds(label, "setShadowOffset:")) {
        CGSize off; off.width = 0; off.height = 0;
        ((void (*)(id, SEL, CGSize))objc_msgSend)(label, S("setShadowOffset:"), off);
    }
}
// v11 perf: downscale via CG bitmap context (thread-safe, no UIKit
// graphics context). Icons/wallpaper were decoded full-size before.
static id downscaleImage(id image, CGFloat maxDim) {
    if (!image || !responds(image, "CGImage") || !responds(image, "size"))
        return image;
    CGSize sz = ((CGSize (*)(id, SEL))objc_msgSend)(image, S("size"));
    CGFloat scale = 1;
    if (responds(image, "scale"))
        scale = ((CGFloat (*)(id, SEL))objc_msgSend)(image, S("scale"));
    CGFloat pw = sz.width * scale, ph = sz.height * scale;
    if (pw <= maxDim && ph <= maxDim) return image;
    CGFloat ratio = maxDim / (pw > ph ? pw : ph);
    unsigned long w = (unsigned long)(pw * ratio + 0.5);
    unsigned long h = (unsigned long)(ph * ratio + 0.5);
    if (w == 0 || h == 0) return image;
    CGImageRef_ cg = ((CGImageRef_ (*)(id, SEL))objc_msgSend)(image, S("CGImage"));
    if (!cg) return image;
    void *csFn = dlsym((void *)-2, "CGColorSpaceCreateDeviceRGB");
    void *ctxFn = dlsym((void *)-2, "CGBitmapContextCreate");
    void *drawFn = dlsym((void *)-2, "CGContextDrawImage");
    void *imgFn = dlsym((void *)-2, "CGBitmapContextCreateImage");
    void *ctxRel = dlsym((void *)-2, "CGContextRelease");
    void *csRel = dlsym((void *)-2, "CGColorSpaceRelease");
    void *cgRel = dlsym((void *)-2, "CGImageRelease");
    if (!csFn || !ctxFn || !drawFn || !imgFn) return image;
    CGColorSpaceRef_ cs = ((CGColorSpaceRef_ (*)(void))csFn)();
    if (!cs) return image;
    CGContextRef_ ctx = ((CGContextRef_ (*)(void *, unsigned long, unsigned long,
        unsigned long, unsigned long, CGColorSpaceRef_, unsigned int))ctxFn)(
        NULL, w, h, 8, 0, cs, 1);
    if (!ctx) { if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs); return image; }
    ((void (*)(CGContextRef_, CGRect, CGImageRef_))drawFn)(
        ctx, rectMake(0, 0, w, h), cg);
    CGImageRef_ out = ((CGImageRef_ (*)(CGContextRef_))imgFn)(ctx);
    if (ctxRel) ((void (*)(CGContextRef_))ctxRel)(ctx);
    if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs);
    if (!out) return image;
    id imgCls = CLS("UIImage");
    id result = (imgCls && responds(imgCls, "imageWithCGImage:"))
        ? ((id (*)(id, SEL, CGImageRef_))objc_msgSend)(imgCls, S("imageWithCGImage:"), out)
        : NULL;
    if (cgRel) ((void (*)(CGImageRef_))cgRel)(out);
    return result ? result : image;
}
// Lighten (light mode) / darken (dark mode) base color for card background.
static id cardColorFromBase(id base, BOOL dark, BOOL hasWallpaper, CGFloat *lumOut) {
    if (lumOut) *lumOut = dark ? 0 : 1;
    if (!base) return NULL;
    CGFloat r = 0, g = 0, b = 0, a = 1;
    if (!responds(base, "getRed:green:blue:alpha:")) return NULL;
    BOOL ok = ((BOOL (*)(id, SEL, CGFloat *, CGFloat *, CGFloat *, CGFloat *))objc_msgSend)(
        base, S("getRed:green:blue:alpha:"), &r, &g, &b, &a);
    if (!ok) return NULL;
    // Glass transparent + icon-color rendering: stronger saturation
    // so the icon tint reads through a more transparent card.
    CGFloat avg = (r + g + b) / 3;
    r = avg + (r - avg) * 1.75; g = avg + (g - avg) * 1.75; b = avg + (b - avg) * 1.75;
    if (r < 0) r = 0; if (r > 1) r = 1;
    if (g < 0) g = 0; if (g > 1) g = 1;
    if (b < 0) b = 0; if (b > 1) b = 1;
    if (dark) { r *= 0.62; g *= 0.62; b *= 0.62; }
    else { r += (1 - r) * 0.34; g += (1 - g) * 0.34; b += (1 - b) * 0.34; }
    if (lumOut) *lumOut = 0.299 * r + 0.587 * g + 0.114 * b;
    id colorCls = CLS("UIColor");
    if (!colorCls) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        colorCls, S("colorWithRed:green:blue:alpha:"),
        r, g, b, hasWallpaper ? (dark ? 0.38 : 0.30) : (dark ? 0.48 : 0.42));
}
static BOOL isDarkMode(id view) {
    id tc = view ? M(view, "traitCollection") : NULL;
    if (!tc || !responds(tc, "userInterfaceStyle")) return NO;
    NSInteger style = ((NSInteger (*)(id, SEL))objc_msgSend)(tc, S("userInterfaceStyle"));
    return style == 2; // UIUserInterfaceStyleDark
}

// Scan Applications on a BACKGROUND queue (v11 perf: was synchronous on
// main thread, decoding full-size icons). Icons downscaled to 144px and
// custom icons + average colors cached here, so buildGrid does no IO.
static id gScanFolders, gScanNames, gScanVersions, gScanIcons, gScanColors, gScanCustom, gScanBundleIds, gScanSigs;
// File stamp for signatures: "<mtime-seconds>:<size>", "-" if absent.
// An in-place update (same .app folder, new version/icon) changes
// the Info.plist/icon stamps even when folder+count stay identical.
static id fileStamp(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id attrs = (fm && path && responds(fm, "attributesOfItemAtPath:error:"))
        ? ((id (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("attributesOfItemAtPath:error:"), path, NULL) : NULL;
    if (!attrs) return nsstr("-");
    id mod = M1(attrs, "objectForKey:", nsstr("NSFileModificationDate"));
    double t = (mod && responds(mod, "timeIntervalSince1970"))
        ? ((double (*)(id, SEL))objc_msgSend)(mod, S("timeIntervalSince1970")) : 0;
    id size = M1(attrs, "objectForKey:", nsstr("NSFileSize"));
    long long sz = (size && responds(size, "longLongValue"))
        ? ((long long (*)(id, SEL))objc_msgSend)(size, S("longLongValue")) : 0;
    id numCls = CLS("NSNumber");
    id tStr = (numCls && responds(numCls, "numberWithLongLong:"))
        ? M(((id (*)(id, SEL, long long))objc_msgSend)(
              numCls, S("numberWithLongLong:"), (long long)t), "stringValue")
        : nsstr("0");
    id sStr = (numCls && responds(numCls, "numberWithLongLong:"))
        ? M(((id (*)(id, SEL, long long))objc_msgSend)(
              numCls, S("numberWithLongLong:"), sz), "stringValue")
        : nsstr("0");
    id out = M1(tStr ? tStr : nsstr("0"), "stringByAppendingString:", nsstr(":"));
    return out ? M1(out, "stringByAppendingString:", sStr ? sStr : nsstr("0"))
               : nsstr("-");
}
static id sigAppend(id sig, id part) {
    id out = sig ? M1(sig, "stringByAppendingString:", nsstr("|")) : nsstr("");
    if (!out) out = nsstr("");
    id p2 = (part && isKind(part, "NSString")) ? part : nsstr("-");
    id r = M1(out, "stringByAppendingString:", p2);
    return r ? r : out;
}
static BOOL strArrayEqual(id a, id b) {
    if (!a || !b || MCount(a) != MCount(b)) return NO;
    for (NSUInteger i = 0; i < MCount(a); i++) {
        id x = MAt(a, i), y = MAt(b, i);
        if (x == y) continue;
        if (!x || !y || !responds(x, "isEqual:") ||
            !((BOOL (*)(id, SEL, id))objc_msgSend)(x, S("isEqual:"), y))
            return NO;
    }
    return YES;
}

// Host app-list sync: the host loads its in-memory app list only
// at launch (and appends on its OWN installs). Apps installed by
// our source/grid installers therefore showed as cards but
// tapping them errored "app not found" until the host restarted.
// After every scan, append any on-disk folder missing from the
// host model (defensive runtime lookup; no-op if the host shape
// differs). Existing/hidden entries are never duplicated.
static BOOL gScanDoneRetryArmed = NO;
static void scanDoneCallback(void *ctx);
// Entry-rescan gate: entering the host used to start a FULL
// background scan (every Info.plist parsed, every icon decoded,
// downscaled and averaged) on every entry more than 1.5s after
// the last one, then scanDone ran another full refresh -- CPU/IO
// churn landing exactly on the entry frame/animation, felt as
// "entering the host stutters". Native home screen does no such
// work on entry. Gate it with a stat-only signature (entry names
// + bundle/Info.plist/LCAppInfo.plist/custom-icon/custom.plist
// stamps, no parsing or decoding): unchanged on disk means no
// scan and no extra refresh at all. Any install/update/uninstall
// or custom change moves a stamp and falls through to the full
// scan exactly as before.
static id gLastCheapSig = NULL;  // sig at last completed full scan
static id gScanCheapSig = NULL;  // sig computed by running scan
static BOOL gEntryCheckInFlight = NO;
static id cheapAppsSignature(void) {
    id appsDir = appsDirPath();
    id entries = dirEntries(appsDir);
    id folders = M(CLS("NSMutableArray"), "array");
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (hasSuffix(e, ".app")) MV1(folders, "addObject:", e);
    }
    if (responds(folders, "sortUsingSelector:"))
        ((void (*)(id, SEL, SEL))objc_msgSend)(
            folders, S("sortUsingSelector:"), S("localizedStandardCompare:"));
    id sig = fileStamp(customPlistPath());
    for (NSUInteger i = 0; i < MCount(folders); i++) {
        id entry = MAt(folders, i);
        id appPath = M1(appsDir, "stringByAppendingPathComponent:", entry);
        sig = sigAppend(sig, entry);
        sig = sigAppend(sig, fileStamp(appPath));
        sig = sigAppend(sig, fileStamp(M1(appPath,
            "stringByAppendingPathComponent:", nsstr("Info.plist"))));
        sig = sigAppend(sig, fileStamp(M1(appPath,
            "stringByAppendingPathComponent:", nsstr("LCAppInfo.plist"))));
        sig = sigAppend(sig, fileStamp(customIconPath(entry)));
    }
    return sig;
}
// ---- persisted scan cache: first-frame-complete cold start ----
// Cold start used to paint wallpaper+header only, then batch the
// cards in after the full background scan (every Info.plist
// parsed, every icon decoded on a low-priority queue) -- icons
// visibly lagged the entry rhythm. Persist the last scan (app
// list + downscaled icon PNGs + average colors + cheap sig) and
// load it synchronously at install, before the first refresh, so
// the first frame already shows every card with icon and name.
// The cheap-signature entry check then calibrates in the
// background: unchanged = no scan at all; install/update/
// uninstall while the host was dead moves a stamp, triggers the
// full rescan with the cached cards kept on screen, and scanDone
// rebuilds only if signatures actually changed. A stale cached
// entry can therefore show only until that calibration lands,
// never long-term. Icons come from our own downscaled PNG files
// only -- no IconServices generation paths.
static id scanCacheDirPath(void) {
    id dir = customDirPath();
    return dir ? M1(dir, "stringByAppendingPathComponent:",
                    nsstr("scancache")) : NULL;
}
static id scanCachePlistPath(void) {
    id dir = customDirPath();
    return dir ? M1(dir, "stringByAppendingPathComponent:",
                    nsstr("scancache.plist")) : NULL;
}
static id scanCacheIconPath(id folder) {
    id dir = scanCacheDirPath();
    id file = folder ? M1(folder, "stringByAppendingString:",
                          nsstr(".png")) : NULL;
    return (dir && file) ? M1(dir, "stringByAppendingPathComponent:",
                              file) : NULL;
}
static id cacheStr(id v) {
    if (v && isKind(v, "NSString")) return v;
    id d = v ? M(v, "description") : NULL;
    return (d && isKind(d, "NSString")) ? d : nsstr("");
}
// Runs on the scan thread after every full scan. Icon files are
// rewritten only when the app signature moved (or file missing);
// orphaned icon files (uninstalled apps) are pruned.
static void writeScanCache(id folders, id names, id versions,
                           id bundleIds, id sigs, id icons,
                           id colors, id cheapSig) {
    if (!folders || !MCount(folders)) return;
    ensureCustomDir();
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id cacheDir = scanCacheDirPath();
    if (fm && cacheDir &&
        responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            cacheDir, YES, NULL, NULL);
    // previous sig per folder, to skip unchanged icon rewrites
    id oldSigByFolder = M(CLS("NSMutableDictionary"), "dictionary");
    id plistPath = scanCachePlistPath();
    id dictCls = CLS("NSDictionary");
    id old = (dictCls && plistPath &&
              responds(dictCls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(
              dictCls, S("dictionaryWithContentsOfFile:"), plistPath)
        : NULL;
    if (old && oldSigByFolder) {
        id of = M1(old, "objectForKey:", nsstr("folders"));
        id os = M1(old, "objectForKey:", nsstr("sigs"));
        if (isKind(of, "NSArray") && isKind(os, "NSArray"))
            for (NSUInteger i = 0; i < MCount(of) && i < MCount(os); i++) {
                id f = MAt(of, i), s = MAt(os, i);
                if (f && s)
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        oldSigByFolder, S("setObject:forKey:"), s, f);
            }
    }
    id nullObj = M(CLS("NSNull"), "null");
    id numCls = CLS("NSNumber");
    id foldersOut = M(CLS("NSMutableArray"), "array");
    id namesOut = M(CLS("NSMutableArray"), "array");
    id versionsOut = M(CLS("NSMutableArray"), "array");
    id bundleOut = M(CLS("NSMutableArray"), "array");
    id sigsOut = M(CLS("NSMutableArray"), "array");
    id colorsOut = M(CLS("NSMutableArray"), "array");
    if (!foldersOut || !namesOut || !versionsOut || !bundleOut ||
        !sigsOut || !colorsOut) return;
    for (NSUInteger i = 0; i < MCount(folders); i++) {
        id folder = cacheStr(MAt(folders, i));
        id sig = cacheStr(MAt(sigs, i));
        MV1(foldersOut, "addObject:", folder);
        MV1(namesOut, "addObject:", cacheStr(MAt(names, i)));
        MV1(versionsOut, "addObject:", cacheStr(MAt(versions, i)));
        MV1(bundleOut, "addObject:", cacheStr(MAt(bundleIds, i)));
        MV1(sigsOut, "addObject:", sig);
        id color = MAt(colors, i);
        id rgb = NULL;
        if (color && !isKind(color, "NSNull") &&
            responds(color, "getRed:green:blue:alpha:") &&
            numCls && responds(numCls, "numberWithDouble:")) {
            CGFloat r = 0, g = 0, b = 0, a = 1;
            if (((BOOL (*)(id, SEL, CGFloat *, CGFloat *, CGFloat *,
                           CGFloat *))objc_msgSend)(
                    color, S("getRed:green:blue:alpha:"),
                    &r, &g, &b, &a)) {
                rgb = M(CLS("NSMutableArray"), "array");
                if (rgb) {
                    double comps[3] = {r, g, b};
                    for (int k = 0; k < 3; k++)
                        MV1(rgb, "addObject:",
                            ((id (*)(id, SEL, double))objc_msgSend)(
                                numCls, S("numberWithDouble:"),
                                comps[k]));
                }
            }
        }
        MV1(colorsOut, "addObject:", rgb ? rgb : nullObj);
        id icon = MAt(icons, i);
        if (icon && !isKind(icon, "NSNull")) {
            id path = scanCacheIconPath(folder);
            id oldSig = oldSigByFolder
                ? M1(oldSigByFolder, "objectForKey:", folder) : NULL;
            BOOL same = oldSig && responds(oldSig, "isEqual:") &&
                ((BOOL (*)(id, SEL, id))objc_msgSend)(
                    oldSig, S("isEqual:"), sig);
            if (path && (!same || !fileExists(path)))
                saveImagePNG(icon, path);
        }
    }
    id dict = M(CLS("NSMutableDictionary"), "dictionary");
    if (!dict) return;
    id pairs[][2] = {
        {foldersOut, nsstr("folders")}, {namesOut, nsstr("names")},
        {versionsOut, nsstr("versions")},
        {bundleOut, nsstr("bundleIds")}, {sigsOut, nsstr("sigs")},
        {colorsOut, nsstr("colors")},
    };
    for (int k = 0; k < 6; k++)
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), pairs[k][0], pairs[k][1]);
    if (cheapSig && isKind(cheapSig, "NSString"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), cheapSig, nsstr("cheapSig"));
    if (plistPath && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            dict, S("writeToFile:atomically:"), plistPath, YES);
    // prune icon files of apps that no longer exist
    id files = dirEntries(cacheDir);
    for (NSUInteger i = 0; i < MCount(files); i++) {
        id f = MAt(files, i);
        if (!hasSuffix(f, ".png")) continue;
        id base = responds(f, "stringByDeletingPathExtension")
            ? M(f, "stringByDeletingPathExtension") : NULL;
        if (base && !arrContains(foldersOut, base) && fm &&
            responds(fm, "removeItemAtPath:error:"))
            ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(
                fm, S("removeItemAtPath:error:"),
                M1(cacheDir, "stringByAppendingPathComponent:", f),
                NULL);
    }
}
// Main thread, install time, before the first refresh. Returns
// YES when the cached list was adopted as the current data (the
// caller then runs the cheap-sig calibration entry check).
static BOOL loadScanCache(void) {
    if (gFolders) return NO;
    id plistPath = scanCachePlistPath();
    id dictCls = CLS("NSDictionary");
    id dict = (dictCls && plistPath &&
               responds(dictCls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(
              dictCls, S("dictionaryWithContentsOfFile:"), plistPath)
        : NULL;
    if (!dict) return NO;
    id folders = M1(dict, "objectForKey:", nsstr("folders"));
    id names = M1(dict, "objectForKey:", nsstr("names"));
    id versions = M1(dict, "objectForKey:", nsstr("versions"));
    id bundleIds = M1(dict, "objectForKey:", nsstr("bundleIds"));
    id sigs = M1(dict, "objectForKey:", nsstr("sigs"));
    id colors = M1(dict, "objectForKey:", nsstr("colors"));
    NSUInteger count = MCount(folders);
    if (!count || !isKind(folders, "NSArray") ||
        MCount(names) != count || MCount(versions) != count ||
        MCount(bundleIds) != count || MCount(sigs) != count)
        return NO;
    id nullObj = M(CLS("NSNull"), "null");
    id foldersOut = retain(M(folders, "mutableCopy"));
    id namesOut = retain(M(names, "mutableCopy"));
    id versionsOut = retain(M(versions, "mutableCopy"));
    id bundleOut = retain(M(bundleIds, "mutableCopy"));
    id sigsOut = retain(M(sigs, "mutableCopy"));
    id iconsOut = retain(M(CLS("NSMutableArray"), "array"));
    id customOut = retain(M(CLS("NSMutableArray"), "array"));
    id colorsOut = retain(M(CLS("NSMutableArray"), "array"));
    if (!foldersOut || !namesOut || !versionsOut || !bundleOut ||
        !sigsOut || !iconsOut || !customOut || !colorsOut)
        return NO;
    id colorCls = CLS("UIColor");
    for (NSUInteger i = 0; i < count; i++) {
        id folder = MAt(folders, i);
        if (!folder || !isKind(folder, "NSString")) return NO;
        // Lazy only: force-decoding every cached icon here (the
        // previous build) blocked the main thread inside the
        // first viewWillAppear, before refresh() could paint the
        // cover, so the first frame committed late and the user
        // saw a black beat (2026-12-15 regression; the build
        // before the cache had no black). Visible icons decode
        // in the render pipeline in the same first frame;
        // offscreen icons never decode until paged to. Custom
        // icons are saved at 144px already, no downscale needed.
        id icon = loadImageLazy(scanCacheIconPath(folder));
        MV1(iconsOut, "addObject:", icon ? icon : nullObj);
        id custom = loadImageLazy(customIconPath(folder));
        MV1(customOut, "addObject:", custom ? custom : nullObj);
        id color = NULL;
        id rgb = (colors && MCount(colors) == count)
            ? MAt(colors, i) : NULL;
        if (rgb && isKind(rgb, "NSArray") && MCount(rgb) >= 3 &&
            colorCls &&
            responds(colorCls, "colorWithRed:green:blue:alpha:")) {
            double comps[3] = {0, 0, 0};
            BOOL ok = YES;
            for (int k = 0; k < 3; k++) {
                id num = MAt(rgb, (NSUInteger)k);
                if (!num || !responds(num, "doubleValue")) ok = NO;
                else comps[k] = ((double (*)(id, SEL))objc_msgSend)(
                    num, S("doubleValue"));
            }
            if (ok)
                color = ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat,
                                CGFloat))objc_msgSend)(
                    colorCls, S("colorWithRed:green:blue:alpha:"),
                    comps[0], comps[1], comps[2], 1.0);
        }
        // No synchronous average-color fallback: it forced a
        // decode + bitmap draw per uncached color on the
        // first-frame path. Colors are persisted by the scan;
        // a missing one stays null (neutral card) until the
        // calibration scan fills it in.
        MV1(colorsOut, "addObject:", color ? color : nullObj);
    }
    gFolders = foldersOut; gNames = namesOut;
    gVersions = versionsOut; gBundleIds = bundleOut;
    gSigs = sigsOut; gIcons = iconsOut;
    gCustomIcons = customOut; gColors = colorsOut;
    // raw-scan memory for scanDone's unchanged check, copied
    // before inject mutates the grid arrays (same as scanDone)
    if (gLastScanFolders) MV(gLastScanFolders, "release");
    if (gLastScanNames) MV(gLastScanNames, "release");
    if (gLastScanVersions) MV(gLastScanVersions, "release");
    if (gLastScanBundleIds) MV(gLastScanBundleIds, "release");
    if (gLastScanSigs) MV(gLastScanSigs, "release");
    gLastScanFolders = retain(M(gFolders, "copy"));
    gLastScanNames = retain(M(gNames, "copy"));
    gLastScanVersions = retain(M(gVersions, "copy"));
    gLastScanBundleIds = retain(M(gBundleIds, "copy"));
    gLastScanSigs = retain(M(gSigs, "copy"));
    id cheapSig = M1(dict, "objectForKey:", nsstr("cheapSig"));
    if (cheapSig && isKind(cheapSig, "NSString")) {
        if (gLastCheapSig) MV(gLastCheapSig, "release");
        gLastCheapSig = retain(cheapSig);
    }
    injectFoldersIntoGrid(); // members out, folder tokens in
    reconcilePagesAfterScan();
    gScanState = 2;
    gScanned = YES;
    gDataVersion++;
    gGridBuilt = NO;
    return YES;
}
static void scanDoneRetryTick(void *ctx) {
    (void)ctx;
    gScanDoneRetryArmed = NO;
    if (!gScanDoneDeferred) return;
    if (gDragging || gridScrolling()) {
        gScanDoneRetryArmed = YES;
        dispatch_after_f(dispatch_time(0, 350000000LL),
                         &_dispatch_main_q, NULL, scanDoneRetryTick);
        return;
    }
    gScanDoneDeferred = NO;
    scanDoneCallback((void *)(long)gScanDoneDeferredGen);
}
static void scanDoneCallback(void *ctx) {
    NSInteger gen = (NSInteger)(long)ctx;
    if (gen != 0 && gen != gScanGen) return; // stale scan (watchdog restart)
    if (gDragging || gridScrolling()) {
        // Never swap arrays / rebuild every card under an
        // in-flight drag or swipe: the entry rescan finishing
        // just as the user starts scrolling was a full rebuild
        // landing mid-gesture (the intermittent scroll hitch).
        // Apply it as soon as the scroll settles instead.
        gScanDoneDeferred = YES;
        gScanDoneDeferredGen = gen;
        if (!gScanDoneRetryArmed) {
            gScanDoneRetryArmed = YES;
            dispatch_after_f(dispatch_time(0, 350000000LL),
                             &_dispatch_main_q, NULL,
                             scanDoneRetryTick);
        }
        return;
    }
    // Anti-flash: keep existing cards only when NOTHING changed.
    // The old check compared folder names only, so an in-place
    // update (same .app folder, e.g. One 1.7.2 -> 2.0.1 installed
    // by the host installer) was discarded and the grid kept
    // showing the old version/icon forever. Signatures cover
    // folder+name+version+bundle+Info.plist/icon stamps.
    // gFolders holds grid items (apps minus folder members plus
    // folder tokens), so compare the raw scan with the last raw scan
    BOOL unchanged = gGridBuilt && gFolders && gPages && gScanFolders &&
        gLastScanFolders &&
        strArrayEqual(gLastScanFolders, gScanFolders) &&
        strArrayEqual(gLastScanNames, gScanNames) &&
        strArrayEqual(gLastScanVersions, gScanVersions) &&
        strArrayEqual(gLastScanBundleIds, gScanBundleIds) &&
        (!gLastScanSigs || !gScanSigs ||
         strArrayEqual(gLastScanSigs, gScanSigs));
    if (unchanged) {
        if (gScanCheapSig) {
            if (gLastCheapSig) MV(gLastCheapSig, "release");
            gLastCheapSig = gScanCheapSig; gScanCheapSig = NULL;
        }
        MV(gScanFolders, "release"); MV(gScanNames, "release");
        MV(gScanVersions, "release"); MV(gScanIcons, "release");
        MV(gScanColors, "release"); MV(gScanCustom, "release");
        MV(gScanBundleIds, "release");
        if (gScanSigs) MV(gScanSigs, "release");
        gScanFolders = gScanNames = gScanVersions = NULL;
        gScanIcons = gScanColors = gScanCustom = gScanBundleIds = NULL;
        gScanSigs = NULL;
        gScanState = 2; gScanned = YES;
        if (gRescanPending) { gRescanPending = NO; rescanApps(); }
        refresh();
        return;
    }
    // Arrays are about to swap: any open menu's bare index would
    // point at a different app (uninstall/reset hitting the wrong
    // target). Close the menu and drop the selection first.
    gSelected = -1;
    hideMenu();
    if (gFolders) MV(gFolders, "release");
    if (gNames) MV(gNames, "release");
    if (gVersions) MV(gVersions, "release");
    if (gIcons) MV(gIcons, "release");
    if (gColors) MV(gColors, "release");
    if (gCustomIcons) MV(gCustomIcons, "release");
    if (gBundleIds) MV(gBundleIds, "release");
    if (gSigs) MV(gSigs, "release");
    gFolders = gScanFolders; gNames = gScanNames; gVersions = gScanVersions;
    gIcons = gScanIcons; gColors = gScanColors; gCustomIcons = gScanCustom;
    gBundleIds = gScanBundleIds; gSigs = gScanSigs;
    if (gScanCheapSig) {
        if (gLastCheapSig) MV(gLastCheapSig, "release");
        gLastCheapSig = gScanCheapSig; gScanCheapSig = NULL;
    }
    // remember the raw scan (copies: inject mutates the grid arrays)
    if (gLastScanFolders) MV(gLastScanFolders, "release");
    if (gLastScanNames) MV(gLastScanNames, "release");
    if (gLastScanVersions) MV(gLastScanVersions, "release");
    if (gLastScanBundleIds) MV(gLastScanBundleIds, "release");
    if (gLastScanSigs) MV(gLastScanSigs, "release");
    gLastScanFolders = retain(M(gFolders, "copy"));
    gLastScanNames = retain(M(gNames, "copy"));
    gLastScanVersions = retain(M(gVersions, "copy"));
    gLastScanBundleIds = retain(M(gBundleIds, "copy"));
    gLastScanSigs = gSigs ? retain(M(gSigs, "copy")) : NULL;
    injectFoldersIntoGrid(); // members out, folder tokens in
    gScanFolders = gScanNames = gScanVersions = NULL;
    gScanIcons = gScanColors = gScanCustom = gScanBundleIds = NULL;
    gScanSigs = NULL;
    gScanState = 2;
    gScanned = YES;
    reconcilePagesAfterScan(); // v11.8 screen assignment + migration
    gDataVersion++;
    gGridBuilt = NO;
    if (gRescanPending) { gRescanPending = NO; rescanApps(); }
    refresh();
}
static void scanWorkCallback(void *ctx) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id foldersOut = retain(M(CLS("NSMutableArray"), "array"));
    id namesOut = retain(M(CLS("NSMutableArray"), "array"));
    id versionsOut = retain(M(CLS("NSMutableArray"), "array"));
    id iconsOut = retain(M(CLS("NSMutableArray"), "array"));
    id colorsOut = retain(M(CLS("NSMutableArray"), "array"));
    id customOut = retain(M(CLS("NSMutableArray"), "array"));
    id bundleOut = retain(M(CLS("NSMutableArray"), "array"));
    id sigsOut = retain(M(CLS("NSMutableArray"), "array"));
    id appsDir = appsDirPath();
    id entries = dirEntries(appsDir);
    id folders = M(CLS("NSMutableArray"), "array");
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (hasSuffix(e, ".app")) MV1(folders, "addObject:", e);
    }
    if (responds(folders, "sortUsingSelector:"))
        ((void (*)(id, SEL, SEL))objc_msgSend)(
            folders, S("sortUsingSelector:"), S("localizedStandardCompare:"));
    // v11.3: saved drag order first, new apps appended after
    {
        id dict = loadCustomNames();
        id order = dict ? M1(dict, "objectForKey:", nsstr("__order__")) : NULL;
        if (order && isKind(order, "NSArray") && MCount(order)) {
            id ordered = M(CLS("NSMutableArray"), "array");
            for (NSUInteger i = 0; i < MCount(order); i++) {
                id f = MAt(order, i);
                if (f && responds(folders, "containsObject:") &&
                    ((BOOL (*)(id, SEL, id))objc_msgSend)(folders, S("containsObject:"), f) &&
                    !((BOOL (*)(id, SEL, id))objc_msgSend)(ordered, S("containsObject:"), f))
                    MV1(ordered, "addObject:", f);
            }
            for (NSUInteger i = 0; i < MCount(folders); i++) {
                id f = MAt(folders, i);
                if (!((BOOL (*)(id, SEL, id))objc_msgSend)(ordered, S("containsObject:"), f))
                    MV1(ordered, "addObject:", f);
            }
            folders = ordered;
        }
    }
    id nullObj = M(CLS("NSNull"), "null");
    for (NSUInteger i = 0; i < MCount(folders); i++) {
        id entry = MAt(folders, i);
        id appPath = M1(appsDir, "stringByAppendingPathComponent:", entry);
        id plistPath = M1(appPath, "stringByAppendingPathComponent:", nsstr("Info.plist"));
        id dictCls = CLS("NSDictionary");
        id info = (dictCls && plistPath && responds(dictCls, "dictionaryWithContentsOfFile:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(dictCls, S("dictionaryWithContentsOfFile:"), plistPath)
            : NULL;
        if (!info) continue;
        id name = M1(info, "objectForKey:", nsstr("CFBundleDisplayName"));
        if (!name) name = M1(info, "objectForKey:", nsstr("CFBundleName"));
        if (!name) name = M(entry, "stringByDeletingPathExtension");
        if (!name) name = entry;
        id version = M1(info, "objectForKey:", nsstr("CFBundleShortVersionString"));
        if (!version) version = M1(info, "objectForKey:", nsstr("CFBundleVersion"));
        if (version && !isKind(version, "NSString")) version = M(version, "description");
        if (!version) version = nsstr("");
        id bundleId = M1(info, "objectForKey:", nsstr("CFBundleIdentifier"));
        if (bundleId && !isKind(bundleId, "NSString")) bundleId = M(bundleId, "description");
        if (!bundleId) bundleId = nsstr("");
        id files = dirEntries(appPath);
        id best = NULL;
        for (NSUInteger j = 0; j < MCount(files); j++) {
            id f = MAt(files, j);
            if (hasPrefix(f, "AppIcon") && hasSuffix(f, ".png")) {
                NSUInteger fl = responds(f, "length")
                    ? ((NSUInteger (*)(id, SEL))objc_msgSend)(f, S("length")) : 0;
                NSUInteger bl = (best && responds(best, "length"))
                    ? ((NSUInteger (*)(id, SEL))objc_msgSend)(best, S("length")) : 0;
                if (!best || fl > bl) best = f;
            }
        }
        // Icon fallback, file IO only (scan thread): host icon cache
        // in the bundle, then Info.plist-declared icon files.
        // YouTube-style apps have no AppIcon*.png in the root.
        if (!best) {
            const char *cacheNames[] = {"LCAppIconLight.png", "LCAppIconDark.png"};
            for (int ci = 0; ci < 2 && !best; ci++) {
                id candPath = M1(appPath, "stringByAppendingPathComponent:",
                                 nsstr(cacheNames[ci]));
                if (candPath && fileExists(candPath)) best = nsstr(cacheNames[ci]);
            }
        }
        if (!best) {
            id iconsDict = M1(info, "objectForKey:", nsstr("CFBundleIcons"));
            id primary = isKind(iconsDict, "NSDictionary")
                ? M1(iconsDict, "objectForKey:", nsstr("CFBundlePrimaryIcon")) : NULL;
            id iconFiles = isKind(primary, "NSDictionary")
                ? M1(primary, "objectForKey:", nsstr("CFBundleIconFiles")) : NULL;
            if (!isKind(iconFiles, "NSArray"))
                iconFiles = M1(info, "objectForKey:", nsstr("CFBundleIconFiles"));
            if (isKind(iconFiles, "NSArray")) {
                const char *sufs[] = {"@3x.png", "@2x.png", ".png", ""};
                for (NSUInteger k = 0; k < MCount(iconFiles) && !best; k++) {
                    id base = MAt(iconFiles, k);
                    if (!isKind(base, "NSString")) continue;
                    for (int si = 0; si < 4 && !best; si++) {
                        id cand = M1(base, "stringByAppendingString:", nsstr(sufs[si]));
                        id candPath = cand ? M1(appPath,
                            "stringByAppendingPathComponent:", cand) : NULL;
                        if (candPath && fileExists(candPath)) best = cand;
                    }
                }
            }
        }
        id icon = NULL;
        id iconPath = best ? M1(appPath, "stringByAppendingPathComponent:", best) : NULL;
        if (iconPath) {
            id imgCls = CLS("UIImage");
            if (imgCls && responds(imgCls, "imageWithContentsOfFile:"))
                icon = ((id (*)(id, SEL, id))objc_msgSend)(
                    imgCls, S("imageWithContentsOfFile:"), iconPath);
        }
        if (icon) icon = downscaleImage(icon, 144);
        id customPath = customIconPath(entry);
        id customIcon = loadImageAt(customPath);
        if (customIcon) customIcon = downscaleImage(customIcon, 144);
        // Signature: any in-place update changes version and/or
        // Info.plist/icon stamps, so scanDone rebuilds the cards.
        id sig = sigAppend(NULL, entry);
        sig = sigAppend(sig, name);
        sig = sigAppend(sig, version);
        sig = sigAppend(sig, bundleId);
        sig = sigAppend(sig, fileStamp(plistPath));
        sig = sigAppend(sig, best ? best : nsstr("-"));
        sig = sigAppend(sig, iconPath ? fileStamp(iconPath) : nsstr("-"));
        sig = sigAppend(sig, fileStamp(customPath));
        MV1(foldersOut, "addObject:", entry);
        MV1(namesOut, "addObject:", name);
        MV1(versionsOut, "addObject:", version);
        MV1(bundleOut, "addObject:", bundleId);
        MV1(sigsOut, "addObject:", sig ? sig : nsstr("-"));
        MV1(iconsOut, "addObject:", icon ? icon : nullObj);
        MV1(customOut, "addObject:", customIcon ? customIcon : nullObj);
        id avg = averageColorOfImage(customIcon ? customIcon : icon);
        MV1(colorsOut, "addObject:", avg ? avg : nullObj);
    }
    if (gScanCheapSig) MV(gScanCheapSig, "release");
    gScanCheapSig = retain(cheapAppsSignature());
    // Persist for first-frame-complete next cold start (bg thread;
    // unchanged icon files are skipped inside).
    writeScanCache(foldersOut, namesOut, versionsOut, bundleOut,
                   sigsOut, iconsOut, colorsOut, gScanCheapSig);
    gScanFolders = foldersOut; gScanNames = namesOut; gScanVersions = versionsOut;
    gScanIcons = iconsOut; gScanColors = colorsOut; gScanCustom = customOut;
    gScanBundleIds = bundleOut; gScanSigs = sigsOut;
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, ctx, scanDoneCallback);
}
static void flushDeferredScanDone(void) {
    // While scrolling, the retry chain owns the deferred apply;
    // flushing here (refreshInner) would rebuild mid-swipe.
    if (!gScanDoneDeferred || gDragging || gridScrolling()) return;
    gScanDoneDeferred = NO;
    dispatch_async_f(&_dispatch_main_q,
                     (void *)(long)gScanDoneDeferredGen, scanDoneCallback);
}
static void scanAppsAsync(void) {
    // Watchdog: a scan that never finished (hung bg work) must not
    // leave the overlay blank forever; restart it after 20s. The
    // generation check in scanDone drops the stale result.
    if (gScanState == 1 && gLastScanStart > 0 &&
        nowSeconds() - gLastScanStart <= 20.0) return;
    if (gScanState != 0 && gScanState != 1) return;
    gScanState = 1;
    gLastScanStart = nowSeconds();
    NSInteger gen = ++gScanGen;
    // dispatch_get_global_queue via dlsym (not in libSystem stub)
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    // Default priority: the scan used to run on the LOW queue and
    // starve behind host-launch work, so cards/icons landed well
    // after the entry rhythm (user: icons cannot keep up). With
    // the persisted cache painting the first frame, a full scan
    // now only runs on first launch / real changes -- exactly
    // when the user is waiting for the list. Still below the
    // main thread, so entry animation keeps priority.
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, (void *)(long)gen, scanWorkCallback);
    else scanWorkCallback((void *)(long)gen);
}
// v11: drop cached scan so next build picks up newly added apps.
static void rescanApps(void) {
    if (gScanState == 1 && gLastScanStart > 0 &&
        nowSeconds() - gLastScanStart <= 20.0) {
        gRescanPending = YES; // scan running: run once more after it
        return;
    }
    gScanState = 0;
    gScanned = NO;
    // Keep old cards on screen during the bg rescan (buildGrid
    // keeps them while gScanState != 2); scanDone rebuilds only
    // if signatures actually changed. No clear = no flash.
    gSelected = -1;
    scanAppsAsync();
}
static void entryCheckDoneCallback(void *ctx) {
    (void)ctx;
    gEntryCheckInFlight = NO;
    id sig = gScanCheapSig; // computed by the bg check
    gScanCheapSig = NULL;
    BOOL same = sig && gLastCheapSig && responds(sig, "isEqual:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(sig, S("isEqual:"), gLastCheapSig);
    if (sig) MV(sig, "release");
    if (same) return; // nothing changed: no scan, no refresh churn
    if (!gEnabled || gAddFlowHidden || gDragging) return;
    rescanApps();
}
static void entryCheckWorkCallback(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    if (gScanCheapSig) MV(gScanCheapSig, "release");
    gScanCheapSig = retain(cheapAppsSignature());
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, entryCheckDoneCallback);
}
// Entry/appear rescan, throttled so viewWillAppear+viewDidAppear+
// tab hooks firing together start one bg scan, not three.
static void rescanAppsOnEntry(void) {
    // Cold start: the deferred cache load (after launch animation)
    // owns the first data load + calibration; an entry rescan
    // here would start a full scan before the cache lands.
    if (gColdCachePending) return;
    if (!gEnabled || gAddFlowHidden || gDragging) return;
    if (gScanState == 1 && gLastScanStart > 0 &&
        nowSeconds() - gLastScanStart <= 20.0) {
        gRescanPending = YES; return;
    }
    double now = nowSeconds();
    if (gScanned && gLastCheapSig) {
        // Cheap stat-only gate first (see cheapAppsSignature):
        // the common entry (nothing installed/updated) costs a
        // few stats on a low-priority queue and nothing else.
        if (gEntryCheckInFlight) return;
        if (gLastScanStart > 0 && now - gLastScanStart < 1.5) return;
        gLastScanStart = now;
        gEntryCheckInFlight = YES;
        void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
        dispatch_queue_t q = fn
            ? ((dispatch_queue_t (*)(long, unsigned long))fn)(-2, 0) : NULL;
        if (q) dispatch_async_f(q, NULL, entryCheckWorkCallback);
        else entryCheckWorkCallback(NULL);
        return;
    }
    if (gScanned && gLastScanStart > 0 && now - gLastScanStart < 1.5) {
        // Install may have landed just after that scan started:
        // one delayed rescan (addFlowRescan re-checks App page).
        cancelDelayed("addFlowRescan:");
        if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("addFlowRescan:"), NULL, 1.6);
        return;
    }
    rescanApps();
}
// Cold-start cover-first, cache after the launch animation.
// Full startup audit (2026-12-15, three black builds in a row;
// d8b4fd06 with no cache had no black, only slow icons):
// frame 1 work is identical to d8b4fd06 (helper class, observers,
// custom.plist prefs, swizzles, wallpaper decode, cover+header
// refresh) and the other modules' queued installs (orbit core +
// orb, sources prefs/helper/swizzles/download session) also
// predate the cache. The ONLY new main-thread block was this
// callback: next-turn was still inside the system launch zoom
// animation, and plist parse + 2N lazy icon file opens +
// inject/reconcile + refresh building EVERY card (glass
// gradient/border, labels, gesture recognizers per card) froze
// that animation on the launch image -- the black beat. It is
// a loading/animation-timing block, not a black cover (cover
// is opaque wallpaper-average color) and not frame rate.
// Defer the whole cache adopt + card build past the launch
// animation (~0.4s): frame 1..animation-end is wallpaper cover
// + header + simple-mode dock hiding only, exactly the
// no-black build's launch; then cached cards batch in whole,
// never one by one, never the native page. Tradeoff: icons
// land right as the zoom settles instead of mid-animation --
// the alternative (building during the zoom) is the black
// beat itself.
static void coldCacheCallback(void *ctx) {
    (void)ctx;
    gColdCachePending = NO;
    if (!gEnabled) return;
    if (!gFolders && loadScanCache()) rescanAppsOnEntry();
    else if (!gFolders && !gScanned) scanAppsAsync();
    refresh(); // build the cached cards in one batch
}
static void scheduleColdCacheLoad(void) {
    if (gColdCachePending || gFolders) return;
    gColdCachePending = YES;
    dispatch_after_f(dispatch_time(0, 400000000LL),
                     &_dispatch_main_q, NULL, coldCacheCallback);
}

// v11.4 glass: simulated frosted glass (translucent dynamic tint +
// top highlight gradient + 1pt light border). Real per-card
// UIVisualEffectView blur over a paging scroll view janks; this
// reads as glass over wallpaper at zero blur cost.
static void applyGlass(id card, CGFloat w, CGFloat h, CGFloat radius, BOOL dark) {
    if (!card) return;
    // Border/gradient colors depend only on appearance: build once
    // per mode and reuse for every card instead of rebuilding the
    // color + colors/locations arrays per card on every rebuild.
    // The cached arrays are never mutated (setColors:/setLocations:
    // copy), and the border UIColor is retained so its CGColor
    // stays alive.
    static id borderColor[2] = {NULL, NULL};
    static id gradColors[2] = {NULL, NULL};
    static id gradLocs = NULL;
    int di = dark ? 1 : 0;
    if (!borderColor[di] || !gradColors[di] || !gradLocs) {
        id white = M(CLS("UIColor"), "whiteColor");
        if (white && responds(white, "colorWithAlphaComponent:")) {
            if (!borderColor[di])
                borderColor[di] = retain(((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    white, S("colorWithAlphaComponent:"), dark ? 0.35 : 0.55));
            if (!gradColors[di]) {
                id c1 = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    white, S("colorWithAlphaComponent:"), dark ? 0.10 : 0.38);
                id c2 = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    white, S("colorWithAlphaComponent:"), 0.02);
                id colors = M(CLS("NSMutableArray"), "array");
                if (colors && c1 && c2) {
                    id cg1 = M(c1, "CGColor"), cg2 = M(c2, "CGColor");
                    if (cg1) MV1(colors, "addObject:", cg1);
                    if (cg2) MV1(colors, "addObject:", cg2);
                    if (MCount(colors) == 2) gradColors[di] = retain(colors);
                }
            }
        }
        if (!gradLocs) {
            id locs = M(CLS("NSMutableArray"), "array");
            id numCls = CLS("NSNumber");
            if (locs && numCls && responds(numCls, "numberWithDouble:")) {
                MV1(locs, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(
                    numCls, S("numberWithDouble:"), 0.0));
                MV1(locs, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(
                    numCls, S("numberWithDouble:"), 0.55));
                if (MCount(locs) == 2) gradLocs = retain(locs);
            }
        }
    }
    id layer = M(card, "layer");
    if (layer) {
        MVD(layer, "setCornerRadius:", radius);
        MVD(layer, "setBorderWidth:", 1);
        id cg = borderColor[di] ? M(borderColor[di], "CGColor") : NULL;
        if (cg && responds(layer, "setBorderColor:"))
            ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
    }
    id gradCls = CLS("CAGradientLayer");
    if (!gradCls) return;
    id grad = M(gradCls, "layer");
    if (!grad) return;
    MVRect(grad, "setFrame:", rectMake(0, 0, w, h));
    MVD(grad, "setCornerRadius:", radius);
    // The gradient clips its own corners so the card/container
    // does NOT need clipsToBounds: corner-radius + masksToBounds
    // on a translucent card with sublayers forces an offscreen
    // mask pass per card on every paging frame. Nothing else in
    // the card reaches the corners (icon/labels/dot are inset,
    // the tap button is transparent), so the mask was pure cost.
    MVB(grad, "setMasksToBounds:", YES);
    if (gradColors[di]) MV1(grad, "setColors:", gradColors[di]);
    if (gradLocs) MV1(grad, "setLocations:", gradLocs);
    if (layer && responds(layer, "addSublayer:"))
        MV1(layer, "addSublayer:", grad);
}

// Settings / menu panels: frosted, slightly translucent
// (real UIVisualEffectView blur + light tint, wallpaper shows
// through blurred). Dark: dark frost + white text; light:
// light frost + black text. Cards keep simulated glass (blur
// over paging scroll janks); panels are static so blur is cheap.
static BOOL addPanelFrost(id panel, CGFloat w, CGFloat h, CGFloat radius, BOOL dark) {
    id blurCls = CLS("UIBlurEffect");
    id fxCls = CLS("UIVisualEffectView");
    if (!blurCls || !fxCls || !responds(blurCls, "effectWithStyle:"))
        return NO;
    // UIBlurEffectStyleSystemThinMaterialDark=17 / Light=12
    id effect = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
        blurCls, S("effectWithStyle:"), dark ? 16 : 11); // ultra-thin: more see-through
    if (!effect || !responds(fxCls, "alloc")) return NO;
    id fx = M(fxCls, "alloc");
    if (!fx || !responds(fx, "initWithEffect:")) return NO;
    fx = ((id (*)(id, SEL, id))objc_msgSend)(fx, S("initWithEffect:"), effect);
    if (!fx) return NO;
    MVRect(fx, "setFrame:", rectMake(0, 0, w, h));
    MVL(fx, "setAutoresizingMask:", 18);
    MVB(fx, "setUserInteractionEnabled:", NO);
    id fxLayer = M(fx, "layer");
    if (fxLayer) {
        MVD(fxLayer, "setCornerRadius:", radius);
        MVB(fxLayer, "setMasksToBounds:", YES);
    }
    MV1(panel, "addSubview:", fx);
    MV(fx, "release");
    return YES;
}
static id panelGlassColor(BOOL dark) {
    id cls = CLS("UIColor");
    if (!cls || !responds(cls, "colorWithRed:green:blue:alpha:"))
        return M(cls, "clearColor");
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        cls, S("colorWithRed:green:blue:alpha:"),
        dark ? 0.08 : 1.0, dark ? 0.08 : 1.0, dark ? 0.10 : 1.0,
        dark ? 0.42 : 0.45);
}
static id panelChipColor(BOOL dark) {
    id cls = CLS("UIColor");
    if (!cls || !responds(cls, "colorWithRed:green:blue:alpha:"))
        return M(cls, "clearColor");
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        cls, S("colorWithRed:green:blue:alpha:"),
        dark ? 1.0 : 0.0, dark ? 1.0 : 0.0, dark ? 1.0 : 0.0,
        dark ? 0.16 : 0.08);
}
static void stylePanelGlass(id panel, CGFloat w, CGFloat h, id hostView) {
    if (!panel) return;
    BOOL dark = isDarkMode(hostView);
    // Frosted micro-transparent: blur layer + slight tint over it;
    // fall back to plain translucent glass if blur unavailable.
    if (addPanelFrost(panel, w, h, 18, dark)) {
        id cls = CLS("UIColor");
        id tint = (cls && responds(cls, "colorWithRed:green:blue:alpha:"))
            ? ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                cls, S("colorWithRed:green:blue:alpha:"),
                dark ? 0.05 : 1.0, dark ? 0.05 : 1.0, dark ? 0.07 : 1.0,
                dark ? 0.20 : 0.16)
            : NULL;
        MV1(panel, "setBackgroundColor:", tint);
    } else {
        MV1(panel, "setBackgroundColor:", panelGlassColor(dark));
    }
    applyGlass(panel, w, h, 18, dark);
    MVB(panel, "setClipsToBounds:", YES);
}

// v11.7 landscape: height is scarce, so shrink reserves and use
// more columns instead of stretching two cards across the width.
static BOOL isLandscapeSize(CGFloat width, CGFloat height) {
    return width > height;
}
// v11.15: v11.7 geometry. Page scroll views span the full screen;
// the first row starts below the header through content top pad
// (header itself transparent, no gradient veil), and the bottom
// reserve is trailing content padding so the last row scrolls
// clear of the indicator/tab bar. No hard clip between header
// and indicator (that was v11.11-v11.14 and clipped rows).
static CGFloat topPadForPage(NSInteger pg, CGFloat width, CGFloat height) {
    (void)pg; // every screen shares the same top pad
    return gHeaderHeight + (isLandscapeSize(width, height) ? 12 : 18);
}
static CGFloat topPadForSize(CGFloat width, CGFloat height) {
    return gHeaderHeight + (isLandscapeSize(width, height) ? 12 : 18); // v11.16 moderate top gap
}
static CGFloat bottomReserveForSize(CGFloat width, CGFloat height) {
    // House/dot/lock indicator line sits at the very bottom:
    // simple mode just above the home indicator. Reserve clears
    // that line so the last row can scroll up above it.
    if (gNavMode) return isLandscapeSize(width, height) ? 36 : 52;
    return isLandscapeSize(width, height) ? 96 : 132;
}
static CGFloat pageViewportHeight(CGFloat height) {
    return height; // full-screen page, v11.7 style
}

// v11.8: vertical content height for one screen holding itemCount
// apps (no limit). At least height+1 so an empty/short screen still
// pull-to-top bounces; bottom reserve lets the last row scroll up
// clear of the indicator/tab bar.
static CGFloat pageContentHeight(NSInteger rowsNeeded, NSInteger cols,
                                 CGFloat cellH, CGFloat topPad,
                                 CGFloat width, CGFloat height) {
    (void)cols;
    CGFloat h = pageViewportHeight(height) + 1;
    if (topPad + bottomReserveForSize(width, height) > h)
        h = topPad + bottomReserveForSize(width, height);
    if (rowsNeeded > 0) {
        CGFloat need = topPad + rowsNeeded * (cellH + 12) - 12 +
                       bottomReserveForSize(width, height);
        if (need > h) h = need;
    }
    return h;
}
// v11.13: no scroll indicator pills on any plugin scroll view.
// Reasserted on every refresh: creation-time flags alone let a
// stray indicator show after rebuilds/rotation on some hosts.
static void hideScrollIndicators(id sv) {
    if (!sv) return;
    if (MB(sv, "showsHorizontalScrollIndicator"))
        MVB(sv, "setShowsHorizontalScrollIndicator:", NO);
    if (MB(sv, "showsVerticalScrollIndicator"))
        MVB(sv, "setShowsVerticalScrollIndicator:", NO);
}
// v11.16 bounce fix: full-screen page scroll views inside the host
// VC get an automatic safe-area content inset, so the resting
// offset sits at -safeTop and a pull-down never bounces back to
// the top row position (looks stuck pulled down). Pin inset
// adjustment to never + zero inset, and reassert bounce flags.
typedef struct { CGFloat top, left, bottom, right; } SGEdgeInsets;
static void pinBounce(id sv, BOOL vertical) {
    if (!sv) return;
    // Reasserted on every refresh for every page: only write the
    // values that actually drifted, so a steady-state refresh
    // does not churn scroll-view layout on each hook.
    if (!MB(sv, "bounces")) MVB(sv, "setBounces:", YES);
    if (MB(sv, "alwaysBounceVertical") != vertical)
        MVB(sv, "setAlwaysBounceVertical:", vertical);
    if (MB(sv, "alwaysBounceHorizontal") == vertical)
        MVB(sv, "setAlwaysBounceHorizontal:", !vertical);
    NSInteger adj = responds(sv, "contentInsetAdjustmentBehavior")
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(
              sv, S("contentInsetAdjustmentBehavior")) : -1;
    if (adj != 2) MVL(sv, "setContentInsetAdjustmentBehavior:", 2); // never
    if (responds(sv, "setContentInset:")) {
        BOOL zero = NO;
        if (responds(sv, "contentInset")) {
            SGEdgeInsets in = ((SGEdgeInsets (*)(id, SEL))objc_msgSend)(
                sv, S("contentInset"));
            zero = in.top == 0 && in.left == 0 &&
                   in.bottom == 0 && in.right == 0;
        }
        if (!zero) {
            SGEdgeInsets z; z.top = 0; z.left = 0; z.bottom = 0; z.right = 0;
            ((void (*)(id, SEL, SGEdgeInsets))objc_msgSend)(
                sv, S("setContentInset:"), z);
        }
    }
    if (responds(sv, "setDecelerationRate:")) {
        CGFloat rate = responds(sv, "decelerationRate")
            ? ((CGFloat (*)(id, SEL))objc_msgSend)(sv, S("decelerationRate"))
            : 0;
        // Horizontal paging overlay settles one page at the Fast
        // rate (home screen); vertical pages glide at Normal.
        // Writing Normal unconditionally here (after tuneNativeScroll
        // set Fast) silently killed the paging momentum.
        CGFloat want = vertical ? 0.998 : 0.99;
        if (rate != want)
            ((void (*)(id, SEL, CGFloat))objc_msgSend)(
                sv, S("setDecelerationRate:"), want);
    }
}
// One vertical-scroll page container (screen) inside the horizontal
// paging overlay. Directional lock on both axes keeps a vertical
// scroll inside a screen from fighting the horizontal page swipe.
static id makePageView(NSInteger pg, CGFloat width, CGFloat height,
                       CGFloat contentH) {
    // Subclass: vertical scroll / horizontal paging must be able
    // to start on a card button (see gridScrollViewClass).
    id pv = M(gridScrollViewClass(), "alloc");
    if (!pv) return NULL;
    pv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        pv, S("initWithFrame:"), rectMake(pg * width, 0, width, height));
    if (!pv) return NULL;
    MVB(pv, "setPagingEnabled:", NO);
    hideScrollIndicators(pv);
    pinBounce(pv, YES);
    // Apple-native scroll vs tap: touch lands immediately
    // (press highlight with no 150ms delay), scrolling cancels
    // the icon tap. Momentum: Normal rate via pinBounce.
    tuneNativeScroll(pv, NO);
    if (responds(pv, "setDelegate:")) MV1(pv, "setDelegate:", gHelper);
    MV1(pv, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
    CGSize pcs; pcs.width = width; pcs.height = contentH;
    if (responds(pv, "setContentSize:"))
        ((void (*)(id, SEL, CGSize))objc_msgSend)(
            pv, S("setContentSize:"), pcs);
    MV1(gOverlay, "addSubview:", pv);
    if (gPageViews) MV1(gPageViews, "addObject:", pv);
    MV(pv, "release"); // owned by overlay + gPageViews
    return pv;
}

// Only the current screen and its immediate neighbours take
// part in compositing. Every screen used to stay visible in
// the paging hierarchy (privacy + home + subs, each card ~7
// layers), so CA walked/blended the whole forest on every
// paging frame even though one screen was on glass. Native
// home screen likewise keeps only nearby pages live. Jiggle /
// drag unhide everything: cross-screen dragging and the
// edge-dwell new-screen flow must see every page.
static void updatePageVisibility(void) {
    if (!gPageViews) return;
    BOOL all = gDragging || gJiggleMode;
    for (NSUInteger i = 0; i < MCount(gPageViews); i++) {
        id pv = MAt(gPageViews, i);
        if (!pv || isKind(pv, "NSNull")) continue;
        NSInteger d = (NSInteger)i - gCurrentPage;
        if (d < 0) d = -d;
        BOOL hide = !all && d > 1;
        if (MB(pv, "isHidden") != hide)
            MVB(pv, "setHidden:", hide);
    }
}
// v11.2: main/sub-screen paging (horizontal paging scroll view, one
// vertical-bounce page container per screen) + three layout modes:
// 0 = two per row (v11 cards), 1 = four per row (icon top, name
// below), 2 = native one per row (original banner style). Keeps
// v11.1 fixes: no clear-before-data (flash), tight top gap, bounce.
// v11.8: screens come from gPages (user assignment), never from
// rows x cols; each screen scrolls vertically without a limit.
static void buildGrid(CGFloat width, CGFloat height) {
    if (!gOverlay || width <= 0 || height <= 0 || gDragging) return;
    if (gScanState != 2) { // bg scan running; keep old cards, never clear
        // Cold start frame 1: cache load is deferred to the next
        // runloop turn (cover-first, see coldCacheCallback) --
        // do not pull it back into this frame. The opaque cover
        // is already up; cards batch in after the launch animation.
        if (!gFolders && gColdCachePending) return;
        // No data yet (e.g. grid enabled after install): adopt the
        // persisted cache so this frame is already complete, then
        // calibrate in the background like the install path.
        if (!gFolders && loadScanCache()) rescanAppsOnEntry();
        else scanAppsAsync();
        if (!gFolders) return; // overlay already opaque: no original list
    }
    NSInteger mode = gLayoutMode;
    if (mode != 0 && mode != 1 && mode != 3 && mode != 4) mode = 0;
    BOOL landscape = isLandscapeSize(width, height);
    // Landscape keeps the chosen scheme (2/3/4) and centers the
    // whole grid block at portrait card width, instead of adding
    // columns / stretching / leaving the block on the left half
    // (user request; also keeps slots valid across rotation).
    NSInteger cols = (mode == 0) ? 2 : (mode == 3) ? 3 : 4; // native=4
    CGFloat gap = 12;
    CGFloat cellW = (width - 32 - gap * (cols - 1)) / cols;
    if (landscape) {
        CGFloat portraitW = width < height ? width : height;
        CGFloat capW = (portraitW - 32 - gap * (cols - 1)) / cols;
        if (capW > 0 && cellW > capW) cellW = capW;
    }
    CGFloat gridBlockW = cols * cellW + gap * (cols - 1);
    CGFloat startX = (width - gridBlockW) / 2;
    if (startX < 16) startX = 16;
    gBuiltStartX = startX;
    if (cellW <= 0) return;
    // v11.7: slightly shorter cards in landscape (icon still fits:
    // 48/44/60pt icons in 64/80/72pt cards).
    CGFloat cellH = landscape ? ((mode == 0) ? 64 : 80)
                              : ((mode == 0) ? 76 : 92);
    // v11.6: original fixed 12pt row gap (v11.5 even distribution
    // stretched rows apart); only the top gap is enlarged a bit
    // (+36 under header vs +22 before) to sit better against the
    // bottom reserve above the indicator/tab bar.
    // v11.7: landscape top gap +12 and bottom reserve 84 (was 150):
    // at 390pt height the old reserves left room for a single row,
    // exploding the page count. Now ~3 rows fit (2 for icon-top).
    CGFloat topPad = topPadForSize(width, height);
    CGFloat rowGap = gap;
    CGFloat startY = topPad;
    gBuiltRowGap = rowGap;
    NSUInteger count = MCount(gFolders);
    // v11.8: ensure assignment matches the app list (normally set by
    // reconcilePagesAfterScan; repair in memory if ever inconsistent,
    // unknown apps go to the home screen end, never auto-paged).
    if (gFolders) {
        NSUInteger flat = 0;
        BOOL orderOK = gPages != NULL && realPageCount() >= 2;
        for (NSInteger pg = 0; pg < realPageCount() && orderOK; pg++) {
            id page = MAt(gPages, (NSUInteger)pg);
            for (NSUInteger j = 0; j < MCount(page); j++, flat++) {
                id a = flat < count ? MAt(gFolders, flat) : NULL;
                id b = MAt(page, j);
                if (!(a == b || (a && responds(a, "isEqual:") &&
                      ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqual:"), b))))
                    orderOK = NO;
            }
        }
        if (orderOK && flat == count) {
            // arrays already match page assignment
        } else if (gPages && flat == count) {
            reorderArraysToPages(); // pages authoritative (folder edits)
            count = MCount(gFolders);
        } else {
            // Repair keeping the privacy screen last and separate:
            // normalize only the normal pages against non-privacy
            // items, then re-append the privacy page as-is.
            BOOL ch = NO;
            id privPage = NULL;
            id normalInput = M(CLS("NSMutableArray"), "array");
            id normalExisting = M(CLS("NSMutableArray"), "array");
            if (gPages && realPageCount() >= 2) {
                privPage = retain(MAt(gPages,
                                      (NSUInteger)privacyPageIndex()));
                for (NSInteger pg = 0; pg < normalPageCount(); pg++)
                    MV1(normalInput, "addObject:",
                        MAt(gPages, (NSUInteger)pg));
            }
            for (NSUInteger i = 0; i < count; i++) {
                id f = MAt(gFolders, i);
                if (f && !(privPage && arrContains(privPage, f)))
                    MV1(normalExisting, "addObject:", f);
            }
            id fixed = normalizePages(normalInput, normalExisting, &ch);
            if (!privPage) privPage = retain(
                M(CLS("NSMutableArray"), "array"));
            if (privPage) MV1(fixed, "addObject:", privPage);
            if (gPages) MV(gPages, "release");
            gPages = fixed;
            if (privPage) MV(privPage, "release");
            reorderArraysToPages();
            count = MCount(gFolders);
        }
    }
    // Slots saved under another scheme (2 -> 3/4) reflow once so
    // icons auto-align to the current column count.
    ensureSlotsAlignedForLayoutMode();
    NSInteger pages = displayPageCount(); // privacy hidden = not built
    // keep current page across rebuilds when possible
    // v11.6 rotation: keep the page we were on (clamped to the new
    // page count). Deriving it from contentOffset/newWidth is wrong
    // mid-rotation, when the offset still uses the old width.
    NSInteger curPage = gCurrentPage; // stay on the page in use
    if (rotationGuardActive() && gRotationKeepPage >= 0)
        curPage = gRotationKeepPage; // rotation: held page wins
    if (curPage < 0) curPage = 0;
    if (curPage > pages - 1) curPage = pages - 1;
    gBuiltCols = cols;
    gBuiltCellW = cellW; gBuiltCellH = cellH;
    // v11.8: preserve each screen's vertical scroll position across
    // rebuilds (drag drop / rename / rotation), clamped below.
    id savedOffsets = M(CLS("NSMutableArray"), "array");
    id numCls2 = CLS("NSNumber");
    if (savedOffsets && numCls2 && responds(numCls2, "numberWithDouble:")) {
        for (NSUInteger i = 0; i < MCount(gPageViews); i++) {
            CGFloat oy = MRect(MAt(gPageViews, i), "bounds").origin.y;
            MV1(savedOffsets, "addObject:",
                ((id (*)(id, SEL, double))objc_msgSend)(
                    numCls2, S("numberWithDouble:"), oy));
        }
    }
    if (gCardViews) MV(gCardViews, "release");
    if (gPageViews) MV(gPageViews, "release");
    gCardViews = retain(M(CLS("NSMutableArray"), "array"));
    gPageViews = retain(M(CLS("NSMutableArray"), "array"));
    // Card views indexed by flattened idx, like the running dots
    // below: screens are built in DISPLAY order (privacy first)
    // while idx follows flattened order (home..privacy), so
    // appending in build order misaligned gCardViews[idx] whenever
    // the privacy screen was visible -- dragging one icon picked
    // up another card's snapshot/frame. Pre-size with NSNull and
    // replace by idx instead.
    if (gCardViews)
        for (NSUInteger i = 0; i < count; i++)
            MV1(gCardViews, "addObject:", M(CLS("NSNull"), "null"));
    // Running dots indexed by flattened idx (display order is
    // privacy-first, so pre-size with NSNull and replace by idx).
    if (gRunningDots) MV(gRunningDots, "release");
    gRunningDots = retain(M(CLS("NSMutableArray"), "array"));
    if (gRunningDots)
        for (NSUInteger i = 0; i < count; i++)
            MV1(gRunningDots, "addObject:", M(CLS("NSNull"), "null"));
    id runningSet = runningAppSet();
    // only now, with data ready, clear old subviews (snapshot by index;
    // v2 hang was while(count>0) on the snapshot copy)
    id subs = M(gOverlay, "subviews");
    NSUInteger subCount = MCount(subs);
    for (NSUInteger i = 0; i < subCount; i++)
        MV(MAt(subs, i), "removeFromSuperview");

    id customNames = loadCustomNames();
    BOOL hasWallpaper = gWallOn && (gWallLoaded ? (gWallImage != NULL)
                                     : fileExists(wallpaperPath()));
    BOOL dark = isDarkMode(gOverlay);
    id fontCls = CLS("UIFont");
    // Per-rebuild constants hoisted out of the per-card loop:
    // classes, text/folder/gray colors and label fonts depend only
    // on appearance + layout mode, not on the card.
    id viewCls = CLS("UIView");
    id colorCls = CLS("UIColor");
    id imageViewCls = CLS("UIImageView");
    id labelCls = CLS("UILabel");
    id buttonCls = CLS("UIButton");
    id longPressCls = CLS("UILongPressGestureRecognizer");
    id nameColor = M(colorCls, dark ? "whiteColor" : "blackColor");
    id grayColor = M(colorCls, "systemGray4Color");
    id folderBoxColor = nameColor;
    if (folderBoxColor && responds(folderBoxColor, "colorWithAlphaComponent:"))
        folderBoxColor = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
            folderBoxColor, S("colorWithAlphaComponent:"), dark ? 0.14 : 0.08);
    id nameFont = (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
        ? ((id (*)(id, SEL, CGFloat))objc_msgSend)(
              fontCls, S("boldSystemFontOfSize:"),
              (mode == 1 || mode == 3 || mode == 4) ? 12 : (mode == 2 ? 17 : 15))
        : NULL;
    id verFont = (fontCls && responds(fontCls, "systemFontOfSize:"))
        ? ((id (*)(id, SEL, CGFloat))objc_msgSend)(
              fontCls, S("systemFontOfSize:"), mode == 2 ? 14 : 13)
        : NULL;
    // one vertical-scroll page container per screen; outer view
    // pages horizontally, inner page scrolls vertically without a
    // count limit and gives pull-to-top bounce (v11.1/v11.8)
    for (NSInteger pg = 0; pg < pages; pg++) {
        NSInteger realPg = realForDisplayPage(pg);
        CGFloat contentH = pageContentHeight(pageMaxRow(realPg, cols) + 1, cols,
                                             cellH,
                                             topPadForPage(pg, width, height),
                                             width, height);
        id pv = makePageView(pg, width, height, contentH);
        if (pv && savedOffsets && (NSInteger)MCount(savedOffsets) == pages &&
            (NSUInteger)pg < MCount(savedOffsets)) {
            id num = MAt(savedOffsets, (NSUInteger)pg);
            CGFloat oy = (num && responds(num, "doubleValue"))
                ? ((double (*)(id, SEL))objc_msgSend)(num, S("doubleValue"))
                : 0;
            CGFloat maxOy = contentH - pageViewportHeight(height);
            if (maxOy < 0) maxOy = 0;
            if (oy < 0) oy = 0;
            if (oy > maxOy) oy = maxOy;
            if (oy > 0 && responds(pv, "setContentOffset:")) {
                CGPoint po; po.x = 0; po.y = oy;
                ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                    pv, S("setContentOffset:"), po);
            }
        }
        // Privacy screen has no title label; empty one explains
        // how to fill it.
        if (pv && !gPrivacyMode && pg == 0) { // privacy first
            if (pageItemCount(realPg) == 0) {
                id hint = M(CLS("UILabel"), "alloc");
                if (hint) {
                    hint = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        hint, S("initWithFrame:"),
                        rectMake(24, height / 2 - 40, width - 48, 80));
                    MV1(hint, "setText:",
                        nsstr("长按抖动后把软件拖到这一屏\n开启隐私空间后这一屏会隐藏"));
                    MVL(hint, "setTextAlignment:", 1);
                    MVL(hint, "setNumberOfLines:", 0);
                    id pf = CLS("UIFont");
                    if (pf && responds(pf, "systemFontOfSize:"))
                        MV1(hint, "setFont:",
                            ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                                pf, S("systemFontOfSize:"), 15));
                    MV1(hint, "setTextColor:",
                        M(CLS("UIColor"), "secondaryLabelColor"));
                    MVB(hint, "setUserInteractionEnabled:", NO);
                    MV1(pv, "addSubview:", hint);
                    MV(hint, "release");
                }
            }
        }
    }
    for (NSInteger pg = 0; pg < pages; pg++) {
     NSInteger realPg = realForDisplayPage(pg);
     // flattened index base of this real page (display order is
     // privacy-first, flattened order stays home..privacy)
     NSUInteger idxBase = 0;
     for (NSInteger q = 0; q < realPg; q++) idxBase += pageItemCount(q);
     CGFloat pageStartY = topPadForPage(pg, width, height);
     id slots = pageSlots(realPg, cols);
     for (NSInteger inPage = 0; inPage < pageItemCount(realPg); inPage++) {
        NSUInteger idx = idxBase + (NSUInteger)inPage;
        if (idx >= count) break;
        NSInteger enc = (slots && inPage < (NSInteger)MCount(slots))
            ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                  MAt(slots, (NSUInteger)inPage), S("integerValue"))
            : slotEncode(inPage / cols, inPage % cols);
        NSInteger col = enc % 16;
        NSInteger row = enc / 16 - 16;
        CGFloat x = startX + col * (cellW + gap);
        CGFloat y = pageStartY + row * (cellH + rowGap);
        id pageParent = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                            ? MAt(gPageViews, (NSUInteger)pg) : NULL;
        if (!pageParent) continue; // gCardViews[idx] stays NSNull
        // v11.3: one container per app so drag can move/hide it whole
        id container = M(viewCls, "alloc");
        if (!container) continue; // gCardViews[idx] stays NSNull
        CGFloat contW = cellW;
        CGFloat contH = cellH;
        container = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            container, S("initWithFrame:"), rectMake(x, y, contW, contH));
        MVB(container, "setUserInteractionEnabled:", YES);
        MV1(pageParent, "addSubview:", container);
        if (gCardViews && idx < MCount(gCardViews) &&
            responds(gCardViews, "replaceObjectAtIndex:withObject:"))
            ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                gCardViews, S("replaceObjectAtIndex:withObject:"),
                idx, container);
        MV(container, "release");
        id parent = container;

        // Card background merged into the container itself: a
        // separate card view was one extra layer per card, and
        // its clipsToBounds forced the offscreen mask pass
        // above. Container carries bg + border + radius; the
        // gradient sublayer (added first, so rearmost) clips
        // its own corners. Visual result is identical.
        CGFloat lum = dark ? 0 : 1;
        {
            id base = idx < MCount(gColors) ? MAt(gColors, idx) : NULL;
            if (isKind(base, "NSNull")) base = NULL;
            // Folder cards use the same translucent icon-color
            // rendering as app cards: base is the blended member
            // icon color (folderBaseColor), no black/white override.
            id bg = cardColorFromBase(base, dark, hasWallpaper, &lum);
            if (!bg) {
                bg = M(colorCls, "secondarySystemBackgroundColor");
                if (bg && responds(bg, "colorWithAlphaComponent:"))
                    bg = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        bg, S("colorWithAlphaComponent:"),
                        hasWallpaper ? (dark ? 0.38 : 0.30)
                                     : (dark ? 0.48 : 0.42));
            }
            if (mode == 4) {
                MV1(container, "setBackgroundColor:", M(colorCls, "clearColor"));
            } else {
                MV1(container, "setBackgroundColor:", bg);
                applyGlass(container, cellW, cellH, mode == 2 ? 22 : 18, dark);
            }
        }
        // Uniform text color by appearance only: dark mode all
        // white, light mode all black. Per-card luminance picks
        // mixed black/white text on similar cards (user report).
        (void)lum;
        BOOL lightText = dark;

        id customIcon = idx < MCount(gCustomIcons) ? MAt(gCustomIcons, idx) : NULL;
        if (isKind(customIcon, "NSNull")) customIcon = NULL;
        id icon = customIcon;
        if (!icon) icon = MAt(gIcons, idx);
        if (isKind(icon, "NSNull")) icon = NULL;
        BOOL iconTop = (mode == 1 || mode == 3 || mode == 4);
        CGFloat iconSize = (mode == 0) ? 48 : (mode == 4 ? 60 : 44);
        CGFloat iconX = iconTop ? x + (cellW - iconSize) / 2 : x + 12;
        CGFloat iconY = iconTop ? y + (mode == 4 ? 2 : 10) : y + (cellH - iconSize) / 2;
        BOOL isFolder = isFolderToken(MAt(gFolders, idx));
        if (isFolder) {
            // folder preview: frosted box with up to 4 member icons
            id def = folderDefByToken(MAt(gFolders, idx));
            id apps = folderApps(def);
            id box = M(viewCls, "alloc");
            if (box) {
                box = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    box, S("initWithFrame:"),
                    rectMake(iconX - x, iconY - y, iconSize, iconSize));
                MV1(box, "setBackgroundColor:", folderBoxColor);
                MVD(M(box, "layer"), "setCornerRadius:", mode == 4 ? 13.5 : 11);
                MVB(box, "setClipsToBounds:", YES);
                MVB(box, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", box);
                if (MCount(apps) == 0) {
                    id iv = M(imageViewCls, "alloc");
                    if (iv) {
                        iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                            iv, S("initWithFrame:"),
                            rectMake(8, 8, iconSize - 16, iconSize - 16));
                        id img = symbolImage("folder.fill");
                        if (img) MV1(iv, "setImage:", img);
                        MV1(iv, "setTintColor:", nameColor);
                        MVL(iv, "setContentMode:", 1);
                        MVB(iv, "setUserInteractionEnabled:", NO);
                        MV1(box, "addSubview:", iv);
                        MV(iv, "release");
                    }
                } else {
                    // Folder preview: at most 4 member icons in a
                    // 2x2 grid (user request); the total count is
                    // shown as text under the folder name instead.
                    NSUInteger total = MCount(apps);
                    CGFloat pad = 4, gap = 3;
                    CGFloat mini = (iconSize - pad * 2 - gap) / 2;
                    NSUInteger cells = total > 4 ? 4 : total;
                    for (NSUInteger mi = 0; mi < cells; mi++) {
                        CGFloat mx = pad + (mi % 2) * (mini + gap);
                        CGFloat my = pad + (mi / 2) * (mini + gap);
                        id miv = M(imageViewCls, "alloc");
                        if (!miv) continue;
                        miv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                            miv, S("initWithFrame:"), rectMake(mx, my, mini, mini));
                        id micon = folderMemberIcon(MAt(apps, mi));
                        if (micon) MV1(miv, "setImage:", micon);
                        else MV1(miv, "setBackgroundColor:", grayColor);
                        MVL(miv, "setContentMode:", 1);
                        MVD(M(miv, "layer"), "setCornerRadius:", 3.5);
                        MVB(miv, "setClipsToBounds:", YES);
                        MVB(miv, "setUserInteractionEnabled:", NO);
                        MV1(box, "addSubview:", miv);
                        MV(miv, "release");
                    }
                }
                MV(box, "release");
            }
        }
        id iconView = isFolder ? NULL : M(imageViewCls, "alloc");
        if (iconView) {
            iconView = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                iconView, S("initWithFrame:"),
                rectMake(iconX - x, iconY - y, iconSize, iconSize));
            if (icon) MV1(iconView, "setImage:", icon);
            else MV1(iconView, "setBackgroundColor:", grayColor);
            MVL(iconView, "setContentMode:", 1);
            MVD(M(iconView, "layer"), "setCornerRadius:", mode == 4 ? 13.5 : (mode == 2 ? 14 : 11));
            MVB(iconView, "setClipsToBounds:", YES);
            MVB(iconView, "setUserInteractionEnabled:", NO);
            MV1(parent, "addSubview:", iconView);
            MV(iconView, "release");
        }
        // Soft-red blinking dot at the card's bottom-right when
        // the app (or a folder member) is open in background.
        {
            id dot = makeRunningDot(contW, contH);
            if (dot) {
                BOOL dotShow = itemIsRunning(idx, runningSet);
                MVB(dot, "setHidden:", !dotShow);
                setRunningDotBlink(dot, dotShow);
                MV1(parent, "addSubview:", dot);
                if (gRunningDots && idx < MCount(gRunningDots) &&
                    responds(gRunningDots, "replaceObjectAtIndex:withObject:"))
                    ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                        gRunningDots, S("replaceObjectAtIndex:withObject:"),
                        idx, dot);
                MV(dot, "release");
            }
        }

        id customName = customNames ? M1(customNames, "objectForKey:", MAt(gFolders, idx)) : NULL;
        id nameText = customName ? customName : MAt(gNames, idx);
        id verText = idx < MCount(gVersions) ? MAt(gVersions, idx) : nsstr("");
        if (iconTop) {
            // three / four per row: name centered under icon, no
            // version. Folders additionally show their app count
            // under the name ("4 个", same text as the
            // two-per-row scheme); empty folders show nothing and
            // keep the name at its normal position.
            NSUInteger folderAppCount = isFolder
                ? MCount(folderApps(folderDefByToken(MAt(gFolders, idx))))
                : 0;
            id nameLabel = M(labelCls, "alloc");
            if (nameLabel) {
                nameLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    nameLabel, S("initWithFrame:"),
                    rectMake(0, (mode == 4 ? 66 : 58) -
                             ((isFolder && folderAppCount > 0) ? 4 : 0),
                             cellW, 20));
                MV1(nameLabel, "setText:", nameText);
                MVL(nameLabel, "setTextAlignment:", 1);
                if (nameFont) MV1(nameLabel, "setFont:", nameFont);
                if (nameColor) MV1(nameLabel, "setTextColor:", nameColor);
                applyTextShadow(nameLabel, lightText);
                MVL(nameLabel, "setNumberOfLines:", 1);
                MVL(nameLabel, "setLineBreakMode:", 4);
                MVB(nameLabel, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", nameLabel);
                MV(nameLabel, "release");
            }
            // Folder count as text under the name; no badge.
            // Empty folders show nothing.
            if (isFolder && folderAppCount > 0) {
                id countLabel = M(labelCls, "alloc");
                if (countLabel) {
                    countLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        countLabel, S("initWithFrame:"),
                        rectMake(0, mode == 4 ? 78 : 70, cellW, 14));
                    MV1(countLabel, "setText:",
                        folderCountLabelText(folderAppCount));
                    MVL(countLabel, "setTextAlignment:", 1);
                    if (fontCls && responds(fontCls, "systemFontOfSize:"))
                        MV1(countLabel, "setFont:",
                            ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                                fontCls, S("systemFontOfSize:"), 10));
                    // Secondary hint: same hue as the name but
                    // softened so it does not compete with it.
                    id countColor = nameColor;
                    if (countColor && responds(countColor, "colorWithAlphaComponent:"))
                        countColor = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                            countColor, S("colorWithAlphaComponent:"), 0.72);
                    if (countColor) MV1(countLabel, "setTextColor:", countColor);
                    applyTextShadow(countLabel, lightText);
                    MVL(countLabel, "setNumberOfLines:", 1);
                    MVB(countLabel, "setUserInteractionEnabled:", NO);
                    MV1(parent, "addSubview:", countLabel);
                    MV(countLabel, "release");
                }
            }
        } else {
            CGFloat textX = x + 12 + iconSize + 10;
            CGFloat pillW = (mode == 2) ? 64 : 0;
            CGFloat textW = cellW - (12 + iconSize + 10) - 8 - (mode == 2 ? pillW + 10 : 0);
            id nameLabel = M(labelCls, "alloc");
            if (nameLabel) {
                nameLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    nameLabel, S("initWithFrame:"),
                    rectMake(textX - x, mode == 2 ? 20 : 16, textW, 22));
                MV1(nameLabel, "setText:", nameText);
                if (nameFont) MV1(nameLabel, "setFont:", nameFont);
                if (nameColor) MV1(nameLabel, "setTextColor:", nameColor);
                applyTextShadow(nameLabel, lightText);
                MVL(nameLabel, "setNumberOfLines:", 1);
                MVL(nameLabel, "setLineBreakMode:", 4);
                MVB(nameLabel, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", nameLabel);
                MV(nameLabel, "release");
            }
            id detailText = verText;
            // Empty folders show no count in any scheme (the
            // version slot carries "0 个" for folders).
            if (isFolder) {
                NSUInteger fc0 = MCount(folderApps(folderDefByToken(MAt(gFolders, idx))));
                detailText = fc0 > 0 ? folderCountLabelText(fc0) : nsstr("");
            }
            if (mode == 2) {
                id bid = idx < MCount(gBundleIds) ? MAt(gBundleIds, idx) : NULL;
                if (bid && responds(bid, "length") &&
                    ((NSUInteger (*)(id, SEL))objc_msgSend)(bid, S("length")) > 0) {
                    id tmp = M1(verText, "stringByAppendingString:", nsstr(" - "));
                    if (tmp) detailText = M1(tmp, "stringByAppendingString:", bid);
                }
            }
            id verLabel = M(labelCls, "alloc");
            if (verLabel) {
                verLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    verLabel, S("initWithFrame:"),
                    rectMake(textX - x, mode == 2 ? 46 : 40, textW, 16));
                MV1(verLabel, "setText:", detailText);
                if (verFont) MV1(verLabel, "setFont:", verFont);
                // full-strength darker text, no shadow
                id vc = nameColor;
                if (vc && responds(vc, "colorWithAlphaComponent:"))
                    vc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        vc, S("colorWithAlphaComponent:"),
                        isFolder ? 0.72 : 1.0);
                if (vc) MV1(verLabel, "setTextColor:", vc);
                applyTextShadow(verLabel, lightText);
                MVL(verLabel, "setNumberOfLines:", 1);
                MVL(verLabel, "setLineBreakMode:", 4);
                MVB(verLabel, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", verLabel);
                MV(verLabel, "release");
            }
            if (mode == 2) {
                // native style launch pill on the right
                id pill = M(viewCls, "alloc");
                if (pill) {
                    pill = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        pill, S("initWithFrame:"),
                        rectMake(cellW - pillW - 14, (cellH - 34) / 2, pillW, 34));
                    id pc = nameColor;
                    if (pc && responds(pc, "colorWithAlphaComponent:"))
                        pc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                            pc, S("colorWithAlphaComponent:"), 0.22);
                    MV1(pill, "setBackgroundColor:", pc);
                    MVD(M(pill, "layer"), "setCornerRadius:", 17);
                    MVB(pill, "setUserInteractionEnabled:", NO);
                    MV1(parent, "addSubview:", pill);
                    MV(pill, "release");
                }
                id pillLabel = M(labelCls, "alloc");
                if (pillLabel) {
                    pillLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        pillLabel, S("initWithFrame:"),
                        rectMake(cellW - pillW - 14, (cellH - 34) / 2, pillW, 34));
                    MV1(pillLabel, "setText:", nsstr("\xe5\x90\xaf\xe5\x8a\xa8")); // launch
                    MVL(pillLabel, "setTextAlignment:", 1);
                    if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                        MV1(pillLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                            fontCls, S("boldSystemFontOfSize:"), 14));
                    if (nameColor) MV1(pillLabel, "setTextColor:", nameColor);
                    applyTextShadow(pillLabel, lightText);
                    MVB(pillLabel, "setUserInteractionEnabled:", NO);
                    MV1(parent, "addSubview:", pillLabel);
                    MV(pillLabel, "release");
                }
            }
        }

        id btn = (buttonCls && responds(buttonCls, "buttonWithType:"))
            ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(buttonCls, S("buttonWithType:"), 0)
            : NULL;
        if (btn) {
            MVRect(btn, "setFrame:", rectMake(0, 0, contW, contH));
            MVL(btn, "setTag:", (NSInteger)idx);
            if (responds(btn, "addTarget:action:forControlEvents:")) {
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    btn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("appTapped:event:"), 64); // TouchUpInside only
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    btn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("cardPressDown:event:"), 1);
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    btn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("cardPressUp:"), 64 | 128 | 256);
            }
            // v10: long-press edit/drag, gated in handler.
            // v11.9 coexistence: never cancel/delay touches, delegate
            // allows simultaneous recognition with host/other-plugin
            // gestures, and never add a second recognizer to a button
            // that already has one (rebuild/recovery stacking).
            BOOL hasLP = NO;
            id existing = responds(btn, "gestureRecognizers")
                ? M(btn, "gestureRecognizers") : NULL;
            for (NSUInteger gi = 0; gi < MCount(existing); gi++)
                if (isKind(MAt(existing, gi), "UILongPressGestureRecognizer"))
                    hasLP = YES;
            id lp = (!hasLP && longPressCls) ? M(longPressCls, "alloc") : NULL;
            if (lp && responds(lp, "initWithTarget:action:")) {
                lp = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                    lp, S("initWithTarget:action:"), gHelper, S("cardLongPressed:"));
                if (lp) {
                    MVD(lp, "setMinimumPressDuration:", gJiggleMode ? 0.05 : 0.9); // jiggle: drag at once
                    MVD(lp, "setAllowableMovement:", 24); // drift-tolerant hold
                    MVB(lp, "setDelaysTouchesBegan:", NO);
                    MVB(lp, "setCancelsTouchesInView:", YES); // v11.10 restored
                    if (responds(btn, "addGestureRecognizer:"))
                        MV1(btn, "addGestureRecognizer:", lp);
                    MV(lp, "release");
                }
            }
            MV1(parent, "addSubview:", btn);
        }
     } // per app in screen
    } // per screen
    // Hidden privacy items keep their pre-sized NSNull card slots,
    // so card indices stay parallel to the flattened arrays.
    CGSize cs; cs.width = width * pages; cs.height = height;
    if (responds(gOverlay, "setContentSize:"))
        ((void (*)(id, SEL, CGSize))objc_msgSend)(gOverlay, S("setContentSize:"), cs);
    CGPoint off; off.x = curPage * width; off.y = 0;
    // A rebuild landing mid-swipe (trait/tab/layout refresh)
    // must not reset the offset: that cancels paging
    // deceleration and strands the page between screens.
    // Same width: keep the live offset, paging settles it.
    if (width == gBuiltWidth &&
        (MB(gOverlay, "isDragging") || MB(gOverlay, "isDecelerating"))) {
        CGFloat ox = MRect(gOverlay, "bounds").origin.x;
        CGFloat maxOx = cs.width - width;
        if (ox < 0) ox = 0;
        if (ox > maxOx) ox = maxOx;
        off.x = ox;
    }
    if (responds(gOverlay, "setContentOffset:"))
        ((void (*)(id, SEL, CGPoint))objc_msgSend)(
            gOverlay, S("setContentOffset:"), off);
    gCurrentPage = curPage;
    gBuiltWidth = width;
    gBuiltHeight = height;
    gBuiltTopPad = startY; // drag math: first-row y in page content
    gBuiltBottomArea = gBottomArea;
    gBuiltHeaderH = gHeaderHeight;
    gBuiltVersion = gDataVersion;
    gBuiltDark = dark;
    gBuiltWall = hasWallpaper;
    gBuiltLayout = mode;
    gGridBuilt = YES;
    gBuildGen++;
    // A rebuild replaces every card view, so the wiggle
    // animation attached to the old cards is gone with them.
    // Nothing re-attached it while jiggle stayed on (the
    // refresh defensive sync only runs outside jiggle), so
    // after executing a menu action (uninstall/rename/reset
    // -> rescan -> rebuild) the icons sat still in jiggle
    // mode until the next tap re-entered setJiggleMode(YES).
    // Re-attach here, at the one place new cards are born;
    // the gen cache inside makes repeat calls free, and the
    // long-press duration is already set per card above.
    if (gJiggleMode) applyWiggleToCards();
    updatePageVisibility();
}

static id topVC(void) {
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    id window = NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr) && !window; i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        id windows = M(scene, "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (MB(w, "isKeyWindow")) { window = w; break; }
        }
        if (!window && MCount(windows)) window = MAt(windows, 0);
    }
    if (!window) {
        id windows = M(app, "windows");
        if (MCount(windows)) window = MAt(windows, 0);
    }
    if (!window) return NULL;
    id vc = M(window, "rootViewController");
    // bounded walk, no unbounded presented chain
    for (int depth = 0; vc && depth < 8; depth++) {
        id presented = M(vc, "presentedViewController");
        if (!presented) break;
        vc = presented;
    }
    return vc;
}
static id topView(void) {
    id vc = topVC();
    return vc ? M(vc, "view") : NULL;
}


// ---- v6: App-tab-only gating ----
// Host tabs: 源 / App / 模块 / 设置 (App = index 1).
// rootVC/findTabBarController run on nearly every hook and
// refresh, and each used to rescan every scene/window and walk
// the child-controller tree. Cache the key window and the tab
// controller, validated on every use: the cached window must
// still be key (a guest taking its own key window invalidates
// it), and the cached tab controller must still be linked to
// the same root in the same window. Anything else rescans, so
// behavior matches the uncached version.
static id gRootWindowCache = NULL;
static id gTabRootCache = NULL;
static id gTabControllerCache = NULL;
static id rootVC(void) {
    if (gRootWindowCache && MB(gRootWindowCache, "isKeyWindow")) {
        id vc = M(gRootWindowCache, "rootViewController");
        if (vc) return vc;
    }
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    id window = NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr) && !window; i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        id windows = M(scene, "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (MB(w, "isKeyWindow")) { window = w; break; }
        }
        if (!window && MCount(windows)) window = MAt(windows, 0);
    }
    if (!window) {
        id windows = M(app, "windows");
        if (MCount(windows)) window = MAt(windows, 0);
    }
    if (window && MB(window, "isKeyWindow") &&
        window != gRootWindowCache) {
        if (gRootWindowCache) MV(gRootWindowCache, "release");
        gRootWindowCache = retain(window);
    }
    return window ? M(window, "rootViewController") : NULL;
}
static id findTabBarControllerInner(id vc, int depth) {
    if (!vc || depth > 6) return NULL;
    if (isKind(vc, "UITabBarController")) return vc;
    id tbc = M(vc, "tabBarController");
    if (tbc) return tbc;
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++) {
        id found = findTabBarControllerInner(MAt(children, i), depth + 1);
        if (found) return found;
    }
    return NULL;
}
static id findTabBarController(id vc, int depth) {
    if (!vc || depth > 6) return NULL;
    if (depth == 0 && vc == gTabRootCache && gTabControllerCache &&
        MB(vc, "isViewLoaded") && MB(gTabControllerCache, "isViewLoaded")) {
        id tbc = gTabControllerCache;
        BOOL linked = (tbc == vc) || M(vc, "tabBarController") == tbc;
        if (!linked) {
            id parent = M(tbc, "parentViewController");
            for (int i = 0; parent && i < 6; i++) {
                if (parent == vc) { linked = YES; break; }
                parent = M(parent, "parentViewController");
            }
        }
        id tbcWindow = M(M(tbc, "view"), "window");
        id rootWindow = M(M(vc, "view"), "window");
        if (linked && tbcWindow && tbcWindow == rootWindow) return tbc;
    }
    id found = findTabBarControllerInner(vc, depth);
    if (depth == 0 && found && MB(vc, "isViewLoaded") &&
        MB(found, "isViewLoaded") && M(M(found, "view"), "window")) {
        if (gTabRootCache != vc) {
            if (gTabRootCache) MV(gTabRootCache, "release");
            gTabRootCache = retain(vc);
        }
        if (gTabControllerCache != found) {
            if (gTabControllerCache) MV(gTabControllerCache, "release");
            gTabControllerCache = retain(found);
        }
    }
    return found;
}
static id findTabBar(id view, int depth) {
    if (!view || depth > 8) return NULL;
    if (isKind(view, "UITabBar")) return view;
    id subs = M(view, "subviews");
    for (NSUInteger i = 0; i < MCount(subs); i++) {
        id found = findTabBar(MAt(subs, i), depth + 1);
        if (found) return found;
    }
    return NULL;
}
static BOOL strEq(id a, const char *b) {
    return a && responds(a, "isEqualToString:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqualToString:"), nsstr(b));
}
static BOOL isAppTitle(id t) {
    return strEq(t, "App") || strEq(t, "Apps") ||
           strEq(t, "\xe5\xba\x94\xe7\x94\xa8"); // 应用
}
// 1 = App page, 0 = other page, -1 = unknown
static NSInteger pageState(void) {
    id root = rootVC();
    if (!root) return -1;
    id tbc = findTabBarController(root, 0);
    if (tbc) {
        id vcs = M(tbc, "viewControllers");
        if (MCount(vcs) >= 2 && responds(tbc, "selectedIndex")) {
            NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(tbc, S("selectedIndex"));
            // cross-check selected tab title when available
            id selVC = M(tbc, "selectedViewController");
            id item = selVC ? M(selVC, "tabBarItem") : NULL;
            id title = item ? M(item, "title") : NULL;
            if (title) return isAppTitle(title) ? 1 : 0;
            return idx == 1 ? 1 : 0;
        }
    }
    id rootView = M(root, "view");
    id tabBar = findTabBar(rootView, 0);
    if (tabBar) {
        id item = M(tabBar, "selectedItem");
        id title = item ? M(item, "title") : NULL;
        if (title) return isAppTitle(title) ? 1 : 0;
    }
    id vc = topVC();
    id navTitle = vc ? M(M(vc, "navigationItem"), "title") : NULL;
    if (navTitle) return isAppTitle(navTitle) ? 1 : 0;
    id vcTitle = vc ? M(vc, "title") : NULL;
    if (vcTitle) return isAppTitle(vcTitle) ? 1 : 0;
    return -1;
}
static id hostTabControllerAny(void);
static id hostView(void) {
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (!tbc) tbc = hostTabControllerAny();
    if (tbc) {
        id selVC = M(tbc, "selectedViewController");
        // unwrap nav controller to its top VC view
        id top = selVC ? M(selVC, "topViewController") : NULL;
        id v = M(top ? top : selVC, "view");
        if (v) return v;
    }
    return topView();
}
// Authoritative host size from the scene interface orientation +
// screen min/max. After a landscape-video guest return the host
// view AND window bounds can both still be the swapped landscape
// size while the status bar / scene are already portrait (and
// vice versa in landscape), so judging against window bounds
// declared the half-screen overlay "correct" and never rebuilt.
static CGSize effectiveHostSize(id view) {
    CGSize zero; zero.width = 0; zero.height = 0;
    id win = view ? M(view, "window") : NULL;
    if (!win && gOverlay) win = M(gOverlay, "window");
    id screen = M(CLS("UIScreen"), "mainScreen");
    CGRect sb = screen ? MRect(screen, "bounds") : rectMake(0, 0, 0, 0);
    CGFloat pw = sb.size.width < sb.size.height ? sb.size.width
                                                 : sb.size.height;
    CGFloat ph = sb.size.width < sb.size.height ? sb.size.height
                                                 : sb.size.width;
    id scene = win ? M(win, "windowScene") : NULL;
    NSInteger orient = (scene && responds(scene, "interfaceOrientation"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(
              scene, S("interfaceOrientation")) : 0;
    if (pw > 0 && ph > 0) {
        // Physical device upright wins over every scene signal.
        // After a landscape-video return the host scene can stay
        // stuck reporting landscape (status bar frame / safe area
        // follow the scene, so they agree with the stuck value),
        // and uprighting the phone then fires no host transition
        // or layout at all -- the grid stayed built at landscape
        // width on the portrait screen, cards on the right half,
        // gear off-screen (user report, repeated). The device
        // orientation is the one signal that cannot be stuck:
        // phone upright means the host page is portrait. Device
        // landscape alone does NOT force landscape here (host UI
        // can be portrait while the phone is still sideways after
        // a return); the scene signals below decide that case.
        id dev = M(CLS("UIDevice"), "currentDevice");
        NSInteger devOrient = (dev && responds(dev, "orientation"))
            ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                  dev, S("orientation")) : 0;
        if (devOrient == 1 || devOrient == 2) { // portrait / upside-down
            CGSize r; r.width = pw; r.height = ph; return r;
        }
        // Actual on-screen UI can disagree with a stuck scene
        // orientation after a landscape-video return: status bar
        // back on top (portrait width) while interfaceOrientation
        // still reports landscape made the grid rebuild at
        // landscape width on the portrait screen -- cards shoved
        // to the right half, gear off-screen (user screenshot).
        // The status-bar frame / window safe area describe the
        // UI the user actually sees; they win over the scene.
        id sbm = scene ? M(scene, "statusBarManager") : NULL;
        CGRect sbf = sbm ? MRect(sbm, "statusBarFrame")
                         : rectMake(0, 0, 0, 0);
        if (sbf.size.width == pw && sbf.size.height > 0 &&
            sbf.size.height < 100) {
            CGSize r; r.width = pw; r.height = ph; return r;
        }
        if (sbf.size.width == ph && sbf.size.height > 0 &&
            sbf.size.height < 100) {
            CGSize r; r.width = ph; r.height = pw; return r;
        }
        if (win && responds(win, "safeAreaInsets")) {
            EdgeInsets_ in = ((EdgeInsets_ (*)(id, SEL))objc_msgSend)(
                win, S("safeAreaInsets"));
            if (in.top > 40 && in.left < 10 && in.right < 10) {
                CGSize r; r.width = pw; r.height = ph; return r;
            }
            if ((in.left > 40 || in.right > 40) && in.top < 10) {
                CGSize r; r.width = ph; r.height = pw; return r;
            }
        }
        if (orient == 1 || orient == 2) { // portrait
            CGSize r; r.width = pw; r.height = ph; return r;
        }
        if (orient == 3 || orient == 4) { // landscape
            CGSize r; r.width = ph; r.height = pw; return r;
        }
        id cs = scene ? M(scene, "coordinateSpace") : NULL;
        CGRect cb = cs ? MRect(cs, "bounds") : rectMake(0, 0, 0, 0);
        if ((cb.size.width == pw && cb.size.height == ph) ||
            (cb.size.width == ph && cb.size.height == pw))
            return cb.size;
    }
    if (win) return MRect(win, "bounds").size;
    if (view) return MRect(view, "bounds").size;
    return zero;
}
// Restore every anchored full-screen ancestor that kept a stale
// landscape size after returning to portrait (all host pages:
// App grid, source, modules, settings native views alike).
// Convert BOUNDS (view coordinates) to the window; converting
// FRAME double-applies the origin and made the anchored test
// fail, skipping the restore after a landscape-video return.
static void restoreHostChain(id view) {
    if (!view) return;
    id win = M(view, "window");
    if (!win && gOverlay) win = M(gOverlay, "window");
    if (!win) return;
    CGSize eff = effectiveHostSize(view);
    CGRect wb = rectMake(0, 0, eff.width, eff.height);
    if (wb.size.width <= 0 || wb.size.height <= 0) return;
    // The window itself can keep the swapped size (orientation
    // unlock force-resized it in landscape); restore a normal-
    // level host window whose size is exactly the swapped pair.
    {
        CGRect winB = MRect(win, "bounds");
        CGFloat lvl = responds(win, "windowLevel")
            ? ((CGFloat (*)(id, SEL))objc_msgSend)(win, S("windowLevel"))
            : 0;
        if (lvl == 0 &&
            winB.size.width == wb.size.height &&
            winB.size.height == wb.size.width) {
            MVRect(win, "setFrame:", wb);
            MVRect(win, "setBounds:", wb);
            if (responds(win, "setNeedsLayout")) MV(win, "setNeedsLayout");
        }
    }
    for (id v = view; v && v != win; v = M(v, "superview")) {
        CGRect vb = MRect(v, "bounds");
        if (vb.size.width == wb.size.width &&
            vb.size.height == wb.size.height) continue;
        CGRect inWin = vb;
        if (responds(v, "convertRect:toView:"))
            inWin = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
                v, S("convertRect:toView:"), vb, NULL);
        BOOL anchored = inWin.origin.x <= 1 && inWin.origin.y <= 1;
        BOOL staleShape = vb.size.width == wb.size.width ||
                          vb.size.height == wb.size.height ||
                          (vb.size.width == wb.size.height &&
                           vb.size.height == wb.size.width);
        if (!anchored || !staleShape) continue;
        CGRect vf = MRect(v, "frame");
        MVRect(v, "setFrame:", rectMake(vf.origin.x, vf.origin.y,
                                        wb.size.width, wb.size.height));
        MVRect(v, "setBounds:", rectMake(vb.origin.x, vb.origin.y,
                                         wb.size.width, wb.size.height));
        if (responds(v, "setNeedsLayout")) MV(v, "setNeedsLayout");
        if (responds(v, "layoutIfNeeded")) MV(v, "layoutIfNeeded");
    }
}
// v11.9 gesture coexistence: plugin gestures must not swallow host /
// other-plugin (multitask, home-gesture) recognizers. Simultaneous
// recognition is allowed (helper delegate), no requireFailure, and
// all plugin recognizers are disabled while a guest is running.
// Reset alpha/transform a press/panel/drag animation may have left
// behind when its completion never ran (background, multitask
// swipe, tab switch mid-touch). Model values only; no animation.
static void resetViewVisual(id v) {
    if (!v) return;
    // Called for every card on every refresh: skip the setters
    // (and the layout/render invalidation they can trigger) when
    // the model values are already reset.
    CGFloat alpha = responds(v, "alpha")
        ? ((CGFloat (*)(id, SEL))objc_msgSend)(v, S("alpha")) : 0;
    if (alpha != 1.0) MVD(v, "setAlpha:", 1.0);
    if (responds(v, "setTransform:")) {
        BOOL identity = NO;
        if (responds(v, "transform")) {
            AffineTransform_ tr = ((AffineTransform_ (*)(id, SEL))objc_msgSend)(
                v, S("transform"));
            identity = tr.a == 1 && tr.b == 0 && tr.c == 0 &&
                       tr.d == 1 && tr.tx == 0 && tr.ty == 0;
        }
        if (!identity) {
            AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
            ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                v, S("setTransform:"), idtr);
        }
    }
}
static void resetCardVisuals(void) {
    if (!gCardViews) return;
    // Placeholders are all the NSNull singleton: pointer compare
    // instead of a class walk per card on every refresh.
    static id nullObj = NULL;
    if (!nullObj) nullObj = M(CLS("NSNull"), "null");
    NSUInteger n = MCount(gCardViews);
    for (NSUInteger i = 0; i < n; i++) {
        id c = MAt(gCardViews, i);
        if (c && c != nullObj) resetViewVisual(c);
    }
}
// Single exit path for every transient state (drag, jiggle, dim
// panels, toast) so none of it can survive a tab
// switch, backgrounding, rotation or a floating-ball home tap and
// come back as a grey dim layer / dead clicks / stale snapshot.
// closePanels=YES also closes settings; NO keeps settings (grid
// toggle / add flow still need it) but closes menu/folder/toast.
// Touches only plugin-owned views; never refreshes the host, so it
// is safe on resign-active while a guest is launching.
static void cancelTransientState(BOOL closePanels) {
    if (gDragging) {
        gCancelNoRefresh = YES; // dragEnd must not write the host here
        dragEnd(YES);
        gCancelNoRefresh = NO;
    } else {
        cancelDelayed("dragEdgeFlip:");
        cancelDelayed("dragAutoScroll:");
        cancelDelayed("dragHoverArm:");
        gDragEdgeDir = 0;
        dragCancelAutoScroll();
        dragHoverClear();
        if (gDragSnapshot) {
            MV(gDragSnapshot, "removeFromSuperview");
            MV(gDragSnapshot, "release");
            gDragSnapshot = NULL;
        }
        if (gOverlay) MVB(gOverlay, "setScrollEnabled:", YES);
        for (NSUInteger i = 0; i < MCount(gPageViews); i++)
            MVB(MAt(gPageViews, i), "setScrollEnabled:", YES);
    }
    if (gJiggleMode) setJiggleMode(NO); // also restores 0.9s + wiggle off
    if (gJiggleDoneBtn) MVB(gJiggleDoneBtn, "setHidden:", YES);
    resetCardVisuals();
    resetViewVisual(gOverlay);
    resetViewVisual(gSettingsBtn);
    resetViewVisual(gAddBtn);
    if (gOverlay) MVB(gOverlay, "setUserInteractionEnabled:", YES);
    if (gSettingsBtn) MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
    if (gAddBtn) MVB(gAddBtn, "setUserInteractionEnabled:", YES);
    if (gRenameField) MV(gRenameField, "resignFirstResponder");
    if (gPrivacyField) MV(gPrivacyField, "resignFirstResponder");
    if (gPrivacyField2) MV(gPrivacyField2, "resignFirstResponder");
    // Face ID resigns active, which lands here via the lifecycle
    // handler. Clearing the pending action then made a successful
    // Face ID reply a no-op: privacy space could neither close
    // nor reopen correctly and the switch looked dead. Preserve
    // the pending action (and the password fallback panel) for
    // the whole auth flow; the reply / password handlers own
    // clearing it and restoring the settings panel.
    BOOL privacyAuthInFlight = gPrivacyAuthBusy ||
                               gPrivacySettingsHiddenForAuth;
    if (!privacyAuthInFlight) {
        BOOL hadPending = gPrivacyPending != 0;
        gPrivacyPending = 0;
        hideMenu();
        if (hadPending && !privacyRestoreSettingsAfterAuth())
            showSettingsPanel(); // switch back to the real state
    }
    if (gFolderView) {
        MVB(gFolderView, "setHidden:", YES);
        MVB(gFolderView, "setUserInteractionEnabled:", YES);
        resetViewVisual(gFolderView);
    }
    if (gFolderOpenId) { MV(gFolderOpenId, "release"); gFolderOpenId = NULL; }
    gFolderMemberIdx = -1;
    if (gGridAddToast) MVB(gGridAddToast, "setHidden:", YES);
    gGridAddToastGen++; // pending toast-hide timer becomes a no-op
    if (closePanels && gSettingsView && !privacyAuthInFlight &&
        !privacyRestoreWindowActive()) {
        MVB(gSettingsView, "setHidden:", YES);
        MVB(gSettingsView, "setUserInteractionEnabled:", YES);
        resetViewVisual(gSettingsView);
    }
    gSuppressTapUntil = 0; // first tap after return must not be eaten
}
static void hideAllPluginUI(void) {
    // v11.10: hide only; never disable interaction (v11.9 left
    // overlay userInteractionEnabled=NO, swallowing all taps)
    cancelTransientState(YES);
    if (gOverlay) MVB(gOverlay, "setHidden:", YES);
    if (gWallView) MVB(gWallView, "setHidden:", YES);
    if (gShadeView) MVB(gShadeView, "setHidden:", YES);
    if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
    if (gSettingsBtn) MVB(gSettingsBtn, "setHidden:", YES);
    if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
    if (gJiggleDoneBtn) MVB(gJiggleDoneBtn, "setHidden:", YES);
    hidePageIndicator();
}

// ---- v11.9: guest app enter/exit recovery ----
// Launching a guest replaces/presents over the host hierarchy
// (multitask window + dock). The old code kept the overlay attached
// to the selected-tab VC view and kept pageState()==1, so on exit
// the grid was half-alive under the host dock / "no running app"
// layer. Now: hide on launch, detect presented guest UI and stay
// hidden while it is up, then on return re-attach to the CURRENT
// host view, clear host multitask residue, and rebuild.
static BOOL classNameContains(id o, const char *sub) {
    if (!o) return NO;
    const char *n = class_getName(object_getClass(o));
    return n && strstr(n, sub) != NULL;
}
static BOOL isAllowedPresented(id vc) {
    return isKind(vc, "UIAlertController") ||
           isKind(vc, "UIImagePickerController") ||
           isKind(vc, "UIDocumentPickerViewController") ||
           isKind(vc, "UIActivityViewController") ||
           classNameContains(vc, "PHPicker") ||
           classNameContains(vc, "SafariViewController");
}
// v11.12: YES only when a guest/multitask VC is actually FOREGROUND:
// presented over the tab hierarchy with a large visible view, or a
// separate normal-level window covering most of the screen. A guest
// kept alive in the background (dock / minimized card / hidden or
// small presented view) is NOT foreground, so returning to the App
// page still restores the grid. Used ONLY as a gate to skip plugin
// work; never to hide UI or disable gestures (v11.9 lesson).
static BOOL viewIsForegroundSized(id view) {
    if (!view || MB(view, "isHidden")) return NO;
    CGFloat alpha = responds(view, "alpha")
        ? ((CGFloat (*)(id, SEL))objc_msgSend)(view, S("alpha")) : 1;
    if (alpha < 0.05) return NO;
    id win = M(view, "window");
    if (!win || MB(win, "isHidden")) return NO;
    CGRect wb = MRect(win, "bounds");
    if (wb.size.width <= 0 || wb.size.height <= 0) return NO;
    CGRect f = MRect(view, "frame");
    id sup = M(view, "superview");
    if (sup && responds(view, "convertRect:toView:"))
        f = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
            view, S("convertRect:toView:"), f, NULL);
    // dock / running-indicator / minimized guest card: small => no
    return f.size.width > wb.size.width * 0.5 &&
           f.size.height > wb.size.height * 0.4;
}
static BOOL guestForegroundActive(void) {
    id root = rootVC();
    if (!root) return NO;
    // Guest/multitask in its OWN key window: rootVC() then returns
    // the guest root (no tab bar controller), the presented-chain
    // and window scans below both miss it, and refresh used to
    // attach the overlay over the guest (grey screen, dead taps).
    // After we have been on the App page, a foreground root with
    // no tab bar controller is a guest/multitask surface: hands off.
    if (!findTabBarController(root, 0) &&
        (gGuestActive || gLastKnownState == 1) &&
        !isAllowedPresented(root) &&
        viewIsForegroundSized(M(root, "view"))) return YES;
    id vc = root;
    for (int depth = 0; vc && depth < 8; depth++) {
        id presented = M(vc, "presentedViewController");
        if (!presented) break;
        if (!isAllowedPresented(presented) &&
            viewIsForegroundSized(M(presented, "view"))) return YES;
        vc = presented;
    }
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    id mainWindow = M(M(root, "view"), "window");
    // A landscape-video guest kept alive behind the host keeps a
    // foreground-sized (portrait-width x landscape-height) window.
    // Counting it as foreground forever blocked every refresh
    // after returning to the App page and uprighting the phone,
    // leaving the grid built at the stale half height. A guest
    // window behind the host's key window is background, however
    // large it still is; only a key guest window (or one ordered
    // above a non-key host window) is truly foreground.
    BOOL mainKey = mainWindow && MB(mainWindow, "isKeyWindow");
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        id windows = M(scene, "windows");
        NSInteger mainIdx = -1;
        for (NSUInteger j = 0; j < MCount(windows); j++)
            if (MAt(windows, j) == mainWindow) mainIdx = (NSInteger)j;
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (!w || w == mainWindow || MB(w, "isHidden")) continue;
            if (mainKey && !MB(w, "isKeyWindow")) continue;
            if (!mainKey && mainIdx >= 0 && (NSInteger)j < mainIdx &&
                !MB(w, "isKeyWindow")) continue;
            CGFloat level = responds(w, "windowLevel")
                ? ((CGFloat (*)(id, SEL))objc_msgSend)(w, S("windowLevel")) : 0;
            if (level != 0) continue; // keyboard/alert windows
            id wroot = M(w, "rootViewController");
            if (wroot && wroot != root &&
                !findTabBarController(wroot, 0) &&
                viewIsForegroundSized(M(wroot, "view"))) return YES;
        }
    }
    return NO;
}
// v11 perf: wallpaper decoded once, downscaled to 1200px, cached.
// (Was: full-size PNG decoded from disk on EVERY refresh.)
static id cachedWallpaper(void) {
    if (!gWallOn) return NULL; // off: hide, file kept
    if (!gWallLoaded) {
        gWallLoaded = YES;
        id wallPath = wallpaperPath();
        gWallFileExists = fileExists(wallPath);
        id img = gWallFileExists ? loadImageAt(wallPath) : NULL;
        if (img) {
            gWallImage = retain(downscaleImage(img, 1200));
            if (!gWallAvgSet) saveWallAvg(gWallImage);
        }
    }
    return gWallImage;
}
static void invalidateWallpaper(void) {
    if (gWallImage) MV(gWallImage, "release");
    gWallImage = NULL;
    gWallLoaded = NO;
    gWallFileExists = NO;
    gGridBuilt = NO;
}

// v11: SF Symbol icon buttons, text fallback if symbol unavailable.
static id symbolImage(const char *name) {
    id cls = CLS("UIImage");
    if (!cls || !responds(cls, "systemImageNamed:")) return NULL;
    return ((id (*)(id, SEL, id))objc_msgSend)(
        cls, S("systemImageNamed:"), nsstr(name));
}
static void setBtnIcon(id btn, const char *symbol, const char *fallback) {
    if (!btn) return;
    id img = symbolImage(symbol);
    if (img && responds(btn, "setImage:forState:")) {
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setImage:forState:"), img, 0);
        // v11.2: larger symbol (~22pt) inside 44pt tap target
        id cfgCls = CLS("UIImageSymbolConfiguration");
        if (cfgCls && responds(cfgCls, "configurationWithPointSize:weight:") &&
            responds(btn, "setPreferredSymbolConfiguration:forImageInState:")) {
            id cfg = ((id (*)(id, SEL, CGFloat, NSInteger))objc_msgSend)(
                cfgCls, S("configurationWithPointSize:weight:"), 22, 5);
            if (cfg) ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                btn, S("setPreferredSymbolConfiguration:forImageInState:"),
                cfg, 0);
        }
        MV1(btn, "setTintColor:", M(CLS("UIColor"), "labelColor"));
        if (responds(btn, "setTitle:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                btn, S("setTitle:forState:"), NULL, 0);
    } else if (fallback && responds(btn, "setTitle:forState:")) {
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitle:forState:"), nsstr(fallback), 0);
    }
}
static void styleCircleBtn(id btn) {
    if (!btn) return;
    id bg = M(CLS("UIColor"), "secondarySystemBackgroundColor");
    if (bg && responds(bg, "colorWithAlphaComponent:"))
        bg = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
            bg, S("colorWithAlphaComponent:"), 0.40); // v11.5 glass
    MV1(btn, "setBackgroundColor:", bg);
    MVD(M(btn, "layer"), "setCornerRadius:", 22); // 44pt circle
    MVD(M(btn, "layer"), "setBorderWidth:", 1);
    {
        id bc = M(CLS("UIColor"), "whiteColor");
        if (bc && responds(bc, "colorWithAlphaComponent:"))
            bc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                bc, S("colorWithAlphaComponent:"), 0.5);
        id cg = bc ? M(bc, "CGColor") : NULL;
        if (cg && responds(M(btn, "layer"), "setBorderColor:"))
            ((void (*)(id, SEL, id))objc_msgSend)(
                M(btn, "layer"), S("setBorderColor:"), cg);
    }
    MVB(btn, "setClipsToBounds:", YES);
}


// ---- nav layout: simple mode (App page only, no dock) vs native.
// Only the host-tab routing for landing on the App page remains;
// the secondary menu / dock center / nav menu were removed.
static BOOL titleHas(id t, const char *sub) {
    if (!t || !responds(t, "UTF8String")) return NO;
    const char *u = ((const char *(*)(id, SEL))objc_msgSend)(t, S("UTF8String"));
    return u && strstr(u, sub) != NULL;
}
static NSInteger tabIndexFor(int kind) { // 0 source 1 app 2 modules 3 settings
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    id vcs = tbc ? M(tbc, "viewControllers") : NULL;
    NSUInteger n = MCount(vcs);
    for (NSUInteger i = 0; i < n; i++) {
        id vc = MAt(vcs, i);
        id item = vc ? M(vc, "tabBarItem") : NULL;
        id t = item ? M(item, "title") : NULL;
        if (!t) t = M(vc, "title");
        if (!t) continue;
        BOOL hit = NO;
        if (kind == 0) hit = titleHas(t, "\xe6\xba\x90") || titleHas(t, "Source") || titleHas(t, "source");
        if (kind == 1) hit = isAppTitle(t);
        if (kind == 2) hit = titleHas(t, "\xe6\xa8\xa1\xe5\x9d\x97") || titleHas(t, "Tweak") || titleHas(t, "Module") || titleHas(t, "\xe6\x8f\x92\xe4\xbb\xb6");
        if (kind == 3) hit = titleHas(t, "\xe8\xae\xbe\xe7\xbd\xae") || titleHas(t, "Setting");
        if (hit) return (NSInteger)i;
    }
    // fork order fallback: source / App / modules / settings
    if ((NSInteger)n > kind) return kind;
    return -1;
}
// Simple/native is broadcast to the gesture plugin. There is
// no dock gesture any more in either mode, so this always
// reports dock-off and the floating ball stays / comes back.
static void postNavMode(void) {
    // Dock is gone in both modes, so the value never changes;
    // broadcast once only. Re-posting on every refresh made the
    // gesture plugin re-show/reset the ball constantly.
    static BOOL posted = NO;
    if (posted) return;
    posted = YES;
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (!center) return;
    id dict = M(CLS("NSMutableDictionary"), "dictionary");
    id numCls = CLS("NSNumber");
    id num = (numCls && responds(numCls, "numberWithBool:"))
        ? ((id (*)(id, SEL, BOOL))objc_msgSend)(numCls, S("numberWithBool:"), NO)
        : NULL;
    if (dict && num)
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), num, nsstr("on"));
    if (responds(center, "postNotificationName:object:userInfo:"))
        ((void (*)(id, SEL, id, id, id))objc_msgSend)(
            center, S("postNotificationName:object:userInfo:"),
            nsstr("LCNavDockModeNotification"), NULL, dict);
}
static void applyHostTabIndex(id tbc, NSInteger idx) {
    if (!tbc || idx < 0) return;
    id vcs = M(tbc, "viewControllers");
    id vc = MAt(vcs, (NSUInteger)idx);
    // SwiftUI-backed tab hosts can revert a bare setSelectedIndex:
    // (selection binding re-asserts on layout). Drive every path a
    // real tab tap drives: selected VC, index, tab bar item, the
    // delegate callback and the tab button's own actions.
    if (vc && responds(tbc, "setSelectedViewController:"))
        MV1(tbc, "setSelectedViewController:", vc);
    if (responds(tbc, "setSelectedIndex:"))
        ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
            tbc, S("setSelectedIndex:"), (NSUInteger)idx);
    id tb = M(tbc, "tabBar");
    id items = tb ? M(tb, "items") : NULL;
    id item = MAt(items, (NSUInteger)idx);
    if (tb && item && responds(tb, "setSelectedItem:"))
        MV1(tb, "setSelectedItem:", item);
    id delegate = M(tbc, "delegate");
    if (tb && item && delegate &&
        responds(delegate, "tabBar:didSelectItem:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            delegate, S("tabBar:didSelectItem:"), tb, item);
    if (delegate && vc &&
        responds(delegate, "tabBarController:didSelectViewController:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            delegate, S("tabBarController:didSelectViewController:"),
            tbc, vc);
    // Tap the real tab button too (hidden tab bar still has its
    // buttons; their actions are what the host binding listens to).
    if (tb) {
        id subs = M(tb, "subviews");
        NSInteger btnIdx = 0;
        for (NSUInteger i = 0; i < MCount(subs); i++) {
            id v = MAt(subs, i);
            if (!v || !classNameContains(v, "TabBarButton")) continue;
            if (btnIdx == idx && responds(v, "sendActionsForControlEvents:"))
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                    v, S("sendActionsForControlEvents:"), 64);
            btnIdx++;
        }
    }
}
static void switchHostTab(int kind) {
    loadEditModeOnce();
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (!tbc) return;
    NSInteger idx = tabIndexFor(kind);
    if (idx < 0) return;
    privacyDisarmRestoreWindow(); // leaving the page: explicit
    hideSettings();
    cancelTransientState(YES);
    applyHostTabIndex(tbc, idx);
    refresh(); // tab hook also fires; idempotent
    // Re-assert after the host layout/binding settles: the first
    // switch used to be silently reverted (module/settings/source
    // taps looked dead) while the panel had already closed.
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        id numCls = CLS("NSNumber");
        id num = (numCls && responds(numCls, "numberWithInteger:"))
            ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), kind) : NULL;
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("navSwitchRetry:"), num, 0.35);
    }
}

// Host tab controller even when rootVC() currently points at a
// guest key window (landscape video return): scan every scene
// window for a tab controller whose tabs look like the host's
// (App plus source/settings). Without this, simple mode could
// not find the native tab bar after a guest return and the dock
// stayed visible / the grid attached under the wrong root.
static id hostTabControllerAny(void) {
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (tbc) return tbc;
    if (gTabControllerCache &&
        M(M(gTabControllerCache, "view"), "window"))
        return gTabControllerCache;
    id app = M(CLS("UIApplication"), "sharedApplication");
    id scenes = M(app, "connectedScenes");
    id sceneArr = scenes ? M(scenes, "allObjects") : NULL;
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        id windows = M(scene, "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            id wroot = w ? M(w, "rootViewController") : NULL;
            id cand = wroot ? findTabBarController(wroot, 0) : NULL;
            if (!cand) continue;
            id vcs = M(cand, "viewControllers");
            BOOL hasApp = NO, hasOther = NO;
            for (NSUInteger k = 0; k < MCount(vcs); k++) {
                id vc = MAt(vcs, k);
                id item = vc ? M(vc, "tabBarItem") : NULL;
                id t = item ? M(item, "title") : NULL;
                if (!t) t = M(vc, "title");
                if (isAppTitle(t)) hasApp = YES;
                else if (titleHas(t, "\xe6\xba\x90") ||
                         titleHas(t, "\xe8\xae\xbe\xe7\xbd\xae") ||
                         titleHas(t, "Source") || titleHas(t, "Setting"))
                    hasOther = YES;
            }
            if (hasApp && hasOther) return cand;
        }
    }
    return NULL;
}
static void applyNavLayout(void) {
    // Simple mode ON: only the App page, no dock bar at all --
    // the native tab bar is hidden and no dock strip / center
    // gesture button is shown. Top-left stays add-software;
    // source / modules / host settings have no App-page entry
    // (turn simple mode off for the native dock), and the
    // floating ball is back for global gestures.
    // Simple mode OFF: native -- original dock bar restored.
    loadEditModeOnce();
    id tbc = hostTabControllerAny();
    id tb = tbc ? M(tbc, "tabBar") : NULL;
    if (tb) {
        if (gNavMode) {
            MVB(tb, "setHidden:", YES);
        } else {
            MVB(tb, "setHidden:", NO);
            MVD(tb, "setAlpha:", 1.0);
            MVB(tb, "setUserInteractionEnabled:", YES);
        }
    }
    postNavMode(); // floating ball back in both modes
}


// v11.12: only reorder when not already frontmost; unconditional
// bringSubviewToFront on every refresh churns the host hierarchy
// and fights the multitask dock for z-order during guest switches.
static void bringFrontIfNeeded(id parent, id sub) {
    if (!parent || !sub || M(sub, "superview") != parent) return;
    id subs = M(parent, "subviews");
    BOOL hostAbove = NO;
    // Only what sits ABOVE sub matters, and sub is normally near
    // the top: scan down from the top and stop at sub instead of
    // walking the whole hierarchy from the bottom every refresh.
    for (NSUInteger i = MCount(subs); i-- > 0; ) {
        id v = MAt(subs, i);
        if (v == sub) break;
        if (isPluginView(v) || MB(v, "isHidden")) continue;
        // multitask dock / tab bar above the grid is expected
        // coexistence, never fight it for z-order
        if (isKind(v, "UITabBar") || classNameContains(v, "Dock") ||
            classNameContains(v, "Multitask")) continue;
        hostAbove = YES;
        break; // remaining scan has no side effects
    }
    if (hostAbove) {
        MV1(parent, "bringSubviewToFront:", sub);
        // bringSubviewToFront is absolute: it also jumps over a
        // tab bar living in the same parent, which is how the
        // bottom bar vanished under the full-screen overlay.
        // Restore the tab bar (only the tab bar) above us.
        id subs2 = M(parent, "subviews");
        for (NSUInteger i = 0; i < MCount(subs2); i++) {
            id v = MAt(subs2, i);
            if (v && v != sub && isKind(v, "UITabBar"))
                MV1(parent, "bringSubviewToFront:", v);
        }
    }
}
// On the App page with no guest up, the host tab bar must be
// visible: a guest/multitask round-trip can leave it hidden or
// faded and nothing else restores it (bottom bar disappears).
// Only un-hide/un-fade; never move its frame or fight a presented
// picker/alert (those sit above it anyway).
static void restoreTabBarIfNeeded(void) {
    loadEditModeOnce();
    if (gNavMode) { applyNavLayout(); return; }
    id root = rootVC();
    if (!root || M(root, "presentedViewController")) return;
    id tb = findTabBar(M(root, "view"), 0);
    if (!tb) return;
    CGFloat alpha = responds(tb, "alpha")
        ? ((CGFloat (*)(id, SEL))objc_msgSend)(tb, S("alpha")) : 1;
    if (MB(tb, "isHidden") || alpha < 0.05) {
        MVB(tb, "setHidden:", NO);
        MVD(tb, "setAlpha:", 1.0);
        MVB(tb, "setUserInteractionEnabled:", YES);
    }
}

// Called only at install and on user actions / page switch. No timer.
// Close any dim panel whose frame no longer matches the page
// (rotation while grid off / add flow / guest): a stale dim is a
// half-screen grey layer with the panel off-screen, clicks dead.
static void closeStaleDims(CGRect bounds) {
    id dims[3] = {gSettingsView, gMenuView, gFolderView};
    for (int di = 0; di < 3; di++) {
        id dim = dims[di];
        if (!dim || MB(dim, "isHidden")) continue;
        if ((dim == gSettingsView || dim == gMenuView) &&
            (gPrivacyPending || gPrivacyAuthBusy ||
             gPrivacySettingsHiddenForAuth)) continue;
        if (dim == gSettingsView && privacyRestoreWindowActive())
            continue;
        CGRect df = MRect(dim, "frame");
        if (df.size.width != bounds.size.width ||
            df.size.height != bounds.size.height) {
            MVB(dim, "setHidden:", YES);
            MVB(dim, "setUserInteractionEnabled:", YES);
            resetViewVisual(dim);
            if (dim == gMenuView) {
                gLongMenuShown = NO;
                if (gRenameField) MV(gRenameField, "resignFirstResponder");
            }
            if (dim == gFolderView && gFolderOpenId) {
                MV(gFolderOpenId, "release");
                gFolderOpenId = NULL;
            }
        }
    }
}

// ---- privacy/home/sub indicator at the very bottom: lock =
// privacy screen (first, only while visible), house = home
// screen (first normal screen), dots = sub-screens.
// Current screen full strength, others dimmed; colors follow
// dark/light mode. Touch-transparent, rebuilt only on change.
static void hidePageIndicator(void) {
    if (gPageIndicator) MVB(gPageIndicator, "setHidden:", YES);
}
static void updatePageIndicator(void) {
    loadEditModeOnce();
    if (!gEnabled || gAddFlowHidden || !gOverlay ||
        MB(gOverlay, "isHidden")) { hidePageIndicator(); return; }
    id view = M(gOverlay, "superview");
    if (!view) { hidePageIndicator(); return; }
    CGRect bounds = MRect(view, "bounds");
    CGFloat width = bounds.size.width, height = bounds.size.height;
    if (width <= 0 || height <= 0) { hidePageIndicator(); return; }
    NSInteger pages = displayPageCount();
    NSInteger cur = gCurrentPage;
    if (cur < 0) cur = 0;
    if (cur > pages - 1) cur = pages - 1;
    NSInteger home = homeDisplayPage();
    BOOL dark = isDarkMode(view);
    static NSInteger sigPages = -1, sigCur = -1, sigHome = -1;
    static BOOL sigDark = NO, sigNav = NO, sigPriv = NO;
    static CGFloat sigW = 0, sigH = 0;
    BOOL same = gPageIndicator && M(gPageIndicator, "superview") == view &&
        !MB(gPageIndicator, "isHidden") && sigPages == pages &&
        sigCur == cur && sigHome == home && sigDark == dark &&
        sigNav == gNavMode && sigPriv == gPrivacyMode &&
        sigW == width && sigH == height;
    if (same) return;
    // Page change mid-swipe is the hot path: the structure
    // (pages/home/mode/size) is unchanged and only the current
    // page moved, so reuse the existing item views and update
    // alpha/dot size in place instead of tearing down and
    // recreating every subview (plus SF Symbol lookups) on
    // each page crossing under the finger.
    if (gPageIndicator && M(gPageIndicator, "superview") == view &&
        !MB(gPageIndicator, "isHidden") && sigPages == pages &&
        sigHome == home && sigDark == dark &&
        sigNav == gNavMode && sigPriv == gPrivacyMode &&
        sigW == width && sigH == height &&
        (NSInteger)MCount(M(gPageIndicator, "subviews")) == pages) {
        sigCur = cur;
        id items = M(gPageIndicator, "subviews");
        CGFloat itemW2 = 18, gap2 = 8;
        CGFloat total2 = pages * itemW2 + (pages - 1) * gap2;
        for (NSInteger pg = 0; pg < pages; pg++) {
            id item = MAt(items, (NSUInteger)pg);
            if (!item) continue;
            BOOL isCur = (pg == cur);
            BOOL isPriv = (!gPrivacyMode && pg == 0);
            if (pg == home || isPriv) {
                MVD(item, "setAlpha:", isCur ? 1.0 : 0.45);
            } else {
                CGFloat d = isCur ? 8 : 7;
                CGFloat x = (width - total2) / 2 +
                            pg * (itemW2 + gap2);
                MVRect(item, "setFrame:",
                       rectMake(x + (itemW2 - d) / 2, (20 - d) / 2, d, d));
                MVD(M(item, "layer"), "setCornerRadius:", d / 2);
                MVD(item, "setAlpha:", isCur ? 1.0 : 0.35);
            }
        }
        return;
    }
    sigPages = pages; sigCur = cur; sigHome = home; sigDark = dark;
    sigNav = gNavMode; sigPriv = gPrivacyMode;
    sigW = width; sigH = height;
    if (!gPageIndicator) {
        gPageIndicator = M(CLS("UIView"), "alloc");
        if (gPageIndicator) gPageIndicator = retain(
            ((id (*)(id, SEL, CGRect))objc_msgSend)(
                gPageIndicator, S("initWithFrame:"),
                rectMake(0, 0, width, 20)));
        if (!gPageIndicator) return;
        MVB(gPageIndicator, "setUserInteractionEnabled:", NO);
        MV1(gPageIndicator, "setBackgroundColor:",
            M(CLS("UIColor"), "clearColor"));
    }
    id subs = M(gPageIndicator, "subviews");
    for (NSUInteger i = 0; i < MCount(subs); i++)
        MV(MAt(subs, i), "removeFromSuperview");
    CGFloat itemW = 18, gap = 8;
    CGFloat total = pages * itemW + (pages - 1) * gap;
    // House/dot/lock line at the very bottom.
    CGFloat y = gNavMode
        ? height - (isLandscapeSize(width, height) ? 26 : 40)
        : height - bottomReserveForSize(width, height) + 4;
    MVRect(gPageIndicator, "setFrame:", rectMake(0, y, width, 20));
    MV1(gPageIndicator, "setBackgroundColor:",
        M(CLS("UIColor"), "clearColor"));
    MVD(M(gPageIndicator, "layer"), "setCornerRadius:", 0);
    id tint = M(CLS("UIColor"), dark ? "whiteColor" : "blackColor");
    for (NSInteger pg = 0; pg < pages; pg++) {
        CGFloat x = (width - total) / 2 + pg * (itemW + gap);
        BOOL isCur = (pg == cur);
        BOOL isPriv = (!gPrivacyMode && pg == 0);
        if (pg == home || isPriv) {
            id iv = M(CLS("UIImageView"), "alloc");
            if (!iv) continue;
            iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                iv, S("initWithFrame:"),
                rectMake(x + 1, 2, 16, 16));
            id img = symbolImage(isPriv ? "lock.fill" : "house.fill");
            if (img) MV1(iv, "setImage:", img);
            MV1(iv, "setTintColor:", tint);
            MVL(iv, "setContentMode:", 1);
            MVD(iv, "setAlpha:", isCur ? 1.0 : 0.45);
            MVB(iv, "setUserInteractionEnabled:", NO);
            MV1(gPageIndicator, "addSubview:", iv);
            MV(iv, "release");
        } else {
            CGFloat d = isCur ? 8 : 7;
            id dot = M(CLS("UIView"), "alloc");
            if (!dot) continue;
            dot = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                dot, S("initWithFrame:"),
                rectMake(x + (itemW - d) / 2, (20 - d) / 2, d, d));
            MV1(dot, "setBackgroundColor:", tint);
            MVD(dot, "setAlpha:", isCur ? 1.0 : 0.35);
            MVD(M(dot, "layer"), "setCornerRadius:", d / 2);
            MVB(dot, "setUserInteractionEnabled:", NO);
            MV1(gPageIndicator, "addSubview:", dot);
            MV(dot, "release");
        }
    }
    if (M(gPageIndicator, "superview") != view) {
        MV(gPageIndicator, "removeFromSuperview");
        MV1(view, "addSubview:", gPageIndicator);
    }
    MVB(gPageIndicator, "setHidden:", NO);
    bringFrontIfNeeded(view, gPageIndicator);
}
// Settings-gear assert: the gear is created/attached only on
// refreshInner's main path, but several exits skip that path
// (guest-foreground gate, other-tab hide, host view/bounds not
// ready, unknown page state at cold start / lifecycle). Those
// triggers are single-shot, so one unlucky exit left the App
// page with no settings icon until the next tab switch (user
// report: sometimes opening shows no settings icon). Arm a
// bounded retry (finite budget, growing delays -- not polling)
// whenever a refresh ends on/near the App page without a
// visible on-screen gear; it stops as soon as the gear shows,
// the user is on another tab, or a guest is foreground.
static BOOL gChromeAssertPending = NO;
static BOOL gChromeAssertInCallback = NO;
static NSInteger gChromeAssertLeft = 0;
static BOOL settingsGearOnScreen(void) {
    if (!gSettingsBtn || MB(gSettingsBtn, "isHidden")) return NO;
    id win = M(gSettingsBtn, "window");
    if (!win || !M(gSettingsBtn, "superview")) return NO;
    CGFloat alpha = responds(gSettingsBtn, "alpha")
        ? ((CGFloat (*)(id, SEL))objc_msgSend)(gSettingsBtn, S("alpha")) : 1;
    if (alpha < 0.05) return NO;
    CGRect f = MRect(gSettingsBtn, "frame");
    if (f.size.width <= 0 || f.size.height <= 0) return NO;
    if (responds(gSettingsBtn, "convertRect:toView:"))
        f = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
            gSettingsBtn, S("convertRect:toView:"), f, NULL);
    CGRect wb = MRect(win, "bounds");
    CGFloat cx = f.origin.x + f.size.width / 2;
    CGFloat cy = f.origin.y + f.size.height / 2;
    return cx >= 0 && cy >= 0 &&
           cx <= wb.size.width && cy <= wb.size.height;
}
static void chromeAssertCallback(void *ctx);
static void scheduleChromeAssert(void) {
    if (settingsGearOnScreen()) return;
    gChromeAssertLeft = 6; // re-arming extends the budget
    if (gChromeAssertPending) return;
    gChromeAssertPending = YES;
    dispatch_async_f(&_dispatch_main_q, NULL, chromeAssertCallback);
}
static void chromeAssertCallback(void *ctx) {
    (void)ctx;
    gChromeAssertPending = NO;
    if (settingsGearOnScreen()) return;
    if (gPrivacyAuthBusy) return; // auth completion refreshes itself
    NSInteger state = pageState();
    if (state == 0) return; // other tab: gear hidden on purpose
    // Unknown (-1) still refreshes: arming already required
    // App-page evidence or a lifecycle-active transition, and
    // refreshInner's unknown-state path is the existing
    // anti-flash/gear-only behavior. Gating unknown out here
    // would kill the cold-start retry this assert exists for.
    if (guestForegroundActive()) return; // guest up: zero interference
    gChromeAssertInCallback = YES;
    refresh();
    gChromeAssertInCallback = NO;
    if (settingsGearOnScreen()) return;
    if (--gChromeAssertLeft <= 0) return;
    // Growing delays cover host settle / tab-binding revert /
    // bounds landing; total budget ~3.9s, then it stops.
    long long delays[5] = {120000000LL, 250000000LL, 500000000LL,
                           1000000000LL, 2000000000LL};
    NSInteger idx = 5 - gChromeAssertLeft;
    if (idx < 0) idx = 0;
    if (idx > 4) idx = 4;
    gChromeAssertPending = YES;
    dispatch_after_f(dispatch_time(0, delays[idx]),
                     &_dispatch_main_q, NULL, chromeAssertCallback);
}
static void refreshInner(void) {
    // Face ID prompt in flight: hooks firing now (resign/active,
    // layout, trait) must not hide/re-front grid or settings.
    // Auth completion refreshes and restores settings itself.
    if (gPrivacyAuthBusy) {
        // Watchdog: if the LA reply is ever lost, busy would block
        // every refresh/lifecycle path until process death.
        if (gPrivacyAuthSince > 0 && nowSeconds() - gPrivacyAuthSince > 30) {
            gPrivacyAuthBusy = NO; gPrivacyAuthSince = 0;
            gPrivacyPending = 0;
            privacyRestoreSettingsAfterAuth();
        } else return;
    }
    if (gRefreshing) { gRefreshPending = YES; return; }
    // v11.12 zero interference: while a guest is foreground, do
    // NOTHING (no rebuild, no re-front, no host-view writes, no
    // window scan). Grid state is left exactly as-is; it is only
    // restored when the user is back on the App page with no guest
    // window up. A background-kept-alive guest does not block this.
    if (guestForegroundActive()) return; // zero interference
    gGuestActive = NO;
    flushDeferredScanDone(); // scan that finished mid-drag
    gRefreshing = YES;
    NSInteger rawState = pageState();
    if (rawState != -1) gLastKnownState = rawState;
    // Orb visibility: floating ball only on the App page (and in
    // guests / card page, judged gesture-side). Module, host
    // settings and source pages hide it. Post on change only.
    {
        static NSInteger lastOrbPage = -2;
        if (rawState != -1 && rawState != lastOrbPage) {
            lastOrbPage = rawState;
            id center = M(CLS("NSNotificationCenter"), "defaultCenter");
            id dict = M(CLS("NSMutableDictionary"), "dictionary");
            id numCls = CLS("NSNumber");
            id num = (numCls && responds(numCls, "numberWithBool:"))
                ? ((id (*)(id, SEL, BOOL))objc_msgSend)(numCls, S("numberWithBool:"), rawState == 1)
                : NULL;
            if (dict && num)
                ((void (*)(id, SEL, id, id))objc_msgSend)(
                    dict, S("setObject:forKey:"), num, nsstr("onApp"));
            if (center && responds(center, "postNotificationName:object:userInfo:"))
                ((void (*)(id, SEL, id, id, id))objc_msgSend)(
                    center, S("postNotificationName:object:userInfo:"),
                    nsstr("LCOrbHostPageNotification"), NULL, dict);
        }
    }
    // v11.4 anti-flash: pageState is often unknown (-1) on the first
    // frame / during tab transition (selectedItem/title not ready).
    // Old code fell into the hide-overlay branch, exposing the
    // original list for a frame. Cover instead when grid mode is on
    // and we last knew we were on Apps, were told an App VC is
    // appearing, or are within 3s of install (launch first frame).
    NSInteger state = rawState;
    if (state == -1 && gEnabled &&
        (gAssumeApps || gLastKnownState == 1 ||
         (gInstallTime > 0 && nowSeconds() - gInstallTime < 3.0)))
        state = 1;
    gAssumeApps = NO;
    // Rotation is not re-entry: mid-rotation pageState often reads
    // unknown (-1) and the built size no longer matches the
    // effective size. Treating that as leaving+re-entering the
    // App page reset gWasOnApps and jumped a sub-screen back to
    // the home screen on landscape (user report). Preserve the
    // current screen across unknown state and size changes;
    // only a known departure (other tab / guest return with
    // matching size) counts as re-entry.
    BOOL sizeChanged = NO;
    if (gGridBuilt && gOverlay) {
        CGSize effNow = effectiveHostSize(gOverlay);
        sizeChanged = effNow.width > 0 &&
            (effNow.width != gBuiltWidth ||
             effNow.height != gBuiltHeight);
    }
    if (sizeChanged) armRotationGuard();
    BOOL rotGuard = rotationGuardActive();
    if (rotGuard && gRotationKeepPage >= 0)
        gCurrentPage = gRotationKeepPage; // undo any snapped jump
    // Re-entry lands on the home screen (first normal screen,
    // after the privacy screen when visible); vertical scroll
    // resets to the top row.
    if (state == 1 && gEnabled && !gAddFlowHidden && !gWasOnApps &&
        !sizeChanged && !rotGuard) {
        gEntryResetScroll = YES;
        gCurrentPage = homeDisplayPage();
        // Re-entering the App page: rescan in background so an
        // in-place update done elsewhere (source page / host
        // installer) shows its new version/icon immediately.
        // Old cards stay until scanDone; rebuild only on change.
        rescanAppsOnEntry();
    }
    // Unknown state (-1, mid-rotation/tab transition) is not a
    // departure: keep the previous on-Apps verdict so the next
    // known refresh does not look like a fresh entry. A known
    // state==0 read during the rotation guard is likewise a
    // mid-rotation misread, not a tab departure: clearing
    // gWasOnApps there made the first settled refresh count as
    // re-entry and jump home even with the size already final.
    if ((rawState != -1 || state == 1) &&
        !(rotGuard && state != 1 && gWasOnApps))
        gWasOnApps = (state == 1 && gEnabled && !gAddFlowHidden);
    // Defensive sync: outside jiggle, card long-press must be the
    // 0.9s anti-mistouch duration with no wiggle. Any path that
    // left jiggle without setJiggleMode(NO) (tab switch, guest
    // return, rebuild race) would otherwise make a plain tap on a
    // folder fire the 0.05s long-press and enter jiggle.
    if (state == 1 && !gJiggleMode && !gDragging) {
        updateCardLongPressDurations();
        applyWiggleToCards();
        resetCardVisuals(); // alpha/transform left by a lost animation
        if (gJiggleDoneBtn) MVB(gJiggleDoneBtn, "setHidden:", YES);
    }
    // v11.12: guest gate above only SKIPS work (never hides or
    // disables), so a false positive can at worst delay a refresh
    // until the next App-page appearance -- taps stay alive.
    // All host pages: a stale landscape-height ancestor chain
    // breaks the native module/settings/source pages too, not
    // just the grid. Restore it on every refresh path.
    if (state == 0 || gAddFlowHidden) restoreHostChain(hostView());
    if (gAddFlowHidden && rawState == 0) {
        // Switched to another tab: add flow is over/abandoned. Clear
        // the temp-hide so returning to App shows the grid again
        // without toggling the grid switch off/on.
        gAddFlowHidden = NO;
        gAddFlowSeenPresented = NO;
        gAddFlowQuietChecks = 0;
    }
    if (gAddFlowHidden) { // add flow: original page exposed, settings only
        cancelTransientState(NO);
        id addHost = hostView();
        if (addHost) closeStaleDims(MRect(addHost, "bounds"));
        scheduleAddFlowCheck();
        applyNavLayout();
        if (gOverlay) MVB(gOverlay, "setHidden:", YES);
        if (gWallView) MVB(gWallView, "setHidden:", YES);
        if (gShadeView) MVB(gShadeView, "setHidden:", YES);
        if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
        if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
        hidePageIndicator();
        id v = addHost;
        if (v && gSettingsBtn) {
            CGRect b = MRect(v, "bounds");
            if (M(gSettingsBtn, "superview") != v) {
                MV(gSettingsBtn, "removeFromSuperview");
                MV1(v, "addSubview:", gSettingsBtn);
            }
            // Native toolbar pills sit at safeTop with 44pt height;
            // align the gear top/center with them exactly.
            MVRect(gSettingsBtn, "setFrame:",
                   rectMake(b.size.width / 2 + 20, safeTopOf(v), 44, 44));
            MVB(gSettingsBtn, "setHidden:", NO);
            resetViewVisual(gSettingsBtn);
            MV1(gSettingsBtn, "setTintColor:",
                M(CLS("UIColor"), "labelColor"));
            MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
            bringFrontIfNeeded(v, gSettingsBtn);
        }
        gRefreshing = NO;
        return;
    }
    if (state == 0) { // other tab: hide grid
        hideAllPluginUI();
        applyNavLayout();
        gRefreshing = NO;
        // Simple mode has no dock and no other-page entry: if the
        // host restored onto source/modules/settings (cold start),
        // the user would be trapped there. Land back on App once.
        if (gNavMode) {
            static BOOL escaping = NO;
            if (!escaping) {
                escaping = YES;
                switchHostTab(1);
                escaping = NO;
            }
        }
        return;
    }
    id view = hostView();
    if (!view) { gRefreshing = NO; return; }
    CGRect bounds = MRect(view, "bounds");
    if (bounds.size.width <= 0 || bounds.size.height <= 0) { gRefreshing = NO; return; }
    // Landscape return: the App page view itself can keep a stale
    // size (landscape height) anchored at the window origin while
    // the window is already portrait again; building the overlay
    // at that size left it covering only the top half with the
    // native list below. This page view is full-screen by design
    // (overlay covers the tab-bar area too), so restore it to the
    // window size before measuring.
    if (state == 1) {
        id win = M(view, "window");
        if (!win && gOverlay) win = M(gOverlay, "window");
        CGSize eff = effectiveHostSize(view);
        CGRect wb = rectMake(0, 0, eff.width, eff.height);
        if (win && wb.size.width > 0 && wb.size.height > 0 &&
            (bounds.size.width != wb.size.width ||
             bounds.size.height != wb.size.height)) {
            restoreHostChain(view);
            bounds = MRect(view, "bounds");
            // If layout reverted the App view to the stale size,
            // attach to the nearest full-size ancestor (tab/root
            // view) instead: the overlay then covers the whole
            // portrait screen and the native list cannot show
            // below it. Next refresh moves back once the App
            // view itself is full-size again.
            if (bounds.size.width != wb.size.width ||
                bounds.size.height != wb.size.height) {
                for (id v = M(view, "superview"); v && v != win;
                     v = M(v, "superview")) {
                    CGRect vb = MRect(v, "bounds");
                    if (vb.size.width == wb.size.width &&
                        vb.size.height == wb.size.height) {
                        view = v;
                        bounds = vb;
                        break;
                    }
                }
            }
            if (bounds.size.width != wb.size.width ||
                bounds.size.height != wb.size.height) {
                // No full-size ancestor (simple mode root chain
                // itself stale): build at window size anyway so
                // the grid/wallpaper cover the portrait screen;
                // the rotation assert keeps retrying the restore.
                bounds = rectMake(0, 0, wb.size.width, wb.size.height);
            }
        }
    }
    CGFloat safeTop = safeTopOf(view);
    BOOL dark = isDarkMode(view); // one trait read per refresh
    // v11.15: fixed v11.7 reserves, no coexist scan/geometry churn
    gHeaderHeight = safeTop + 48;
    gBottomArea = bottomReserveForSize(bounds.size.width,
                                       bounds.size.height);

    // single settings entry (created once)
    if (!gSettingsBtn) {
        id btnCls = CLS("UIButton");
        if (btnCls && responds(btnCls, "buttonWithType:"))
            gSettingsBtn = retain(((id (*)(id, SEL, NSInteger))objc_msgSend)(
                btnCls, S("buttonWithType:"), 1));
        if (gSettingsBtn) {
            styleCircleBtn(gSettingsBtn);
            setBtnIcon(gSettingsBtn, "gearshape", "\xe8\xae\xbe\xe7\xbd\xae");
            if (responds(gSettingsBtn, "addTarget:action:forControlEvents:")) {
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gSettingsBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("settingsTapped:"), 64);
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gSettingsBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("pressDown:"), 1);
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gSettingsBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("pressUp:"), 64 | 128 | 256);
            }
        }
    }
    // v11: "+ add" button, left side of header (grid mode only)
    if (!gAddBtn) {
        id btnCls = CLS("UIButton");
        if (btnCls && responds(btnCls, "buttonWithType:"))
            gAddBtn = retain(((id (*)(id, SEL, NSInteger))objc_msgSend)(
                btnCls, S("buttonWithType:"), 1));
        if (gAddBtn) {
            styleCircleBtn(gAddBtn);
            loadEditModeOnce();
            setBtnIcon(gAddBtn, "plus", "+");
            if (responds(gAddBtn, "addTarget:action:forControlEvents:")) {
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gAddBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("addTapped:"), 64);
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gAddBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("pressDown:"), 1);
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gAddBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("pressUp:"), 64 | 128 | 256);
            }
        }
    }

    if (gEnabled && state == 1) {
        // v8: overlay covers the WHOLE screen top to bottom, including
        // the tab bar area. Turning grid mode off in the settings panel
        // hides it and restores the original interface.
        CGRect of = rectMake(0, 0, bounds.size.width, bounds.size.height);
        if (!gOverlay) {
            // Subclass: paging swipe must start on icons too
            // (see gridScrollViewClass).
            gOverlay = M(gridScrollViewClass(), "alloc");
            if (gOverlay) {
                gOverlay = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                    gOverlay, S("initWithFrame:"), of));
                MVL(gOverlay, "setAutoresizingMask:", 18);
                // v11.2: horizontal paging (main/sub screens); each
                // page container bounces vertically on pull-to-top
                MVB(gOverlay, "setPagingEnabled:", YES);
                MVB(gOverlay, "setShowsHorizontalScrollIndicator:", NO);
                MVB(gOverlay, "setShowsVerticalScrollIndicator:", NO);
                MVB(gOverlay, "setBounces:", YES);
                MVB(gOverlay, "setAlwaysBounceVertical:", NO);
                MVB(gOverlay, "setAlwaysBounceHorizontal:", YES);
                tuneNativeScroll(gOverlay, YES); // paging: Fast rate
                if (responds(gOverlay, "setDelegate:"))
                    MV1(gOverlay, "setDelegate:", gHelper);
                // v11.5: paint placeholder color at creation, before
                // any unhide, so first frame is never black/blank
                MV1(gOverlay, "setBackgroundColor:",
                    placeholderColor(dark));
            }
        }
        if (gOverlay) {
            // v11.5 black-flash fix: opaque+clearColor renders BLACK.
            // Opaque only when we paint a solid placeholder/system
            // color; over wallpaper the overlay must be non-opaque.
            // v11.18: decode wallpaper (and cache its average)
            // BEFORE computing the placeholder, so even the very
            // first cover is wallpaper-colored, never light/black
            id wallImg = cachedWallpaper();
            // cachedWallpaper just resolved existence; no per-refresh
            // fileExists syscall on the hot path
            BOOL wallFile = gWallOn && gWallFileExists;
            id phColor = placeholderColor(dark);
            // host view + window get placeholder bg so even the
            // frame before overlay attaches (and any area the
            // overlay does not cover yet) is wallpaper-colored,
            // not black (v11.18: window bg was a black-flash path
            // when the host window defaulted dark)
            if (phColor) {
                MV1(view, "setBackgroundColor:", phColor);
                id win = M(view, "window");
                if (win) MV1(win, "setBackgroundColor:", phColor);
            }
            MVB(gOverlay, "setPagingEnabled:", YES);
            MVB(gOverlay, "setBounces:", YES);
            MVB(gOverlay, "setAlwaysBounceVertical:", NO);
            MVB(gOverlay, "setAlwaysBounceHorizontal:", YES);
            tuneNativeScroll(gOverlay, YES); // paging: Fast rate
            if (wallImg) {
                if (!gWallView) {
                    gWallView = M(CLS("UIImageView"), "alloc");
                    if (gWallView) gWallView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gWallView, S("initWithFrame:"), of));
                }
                if (gWallView) {
                    if (phColor && M(gWallView, "backgroundColor") != phColor)
                        MV1(gWallView, "setBackgroundColor:", phColor);
                    if (M(gWallView, "image") != wallImg)
                        MV1(gWallView, "setImage:", wallImg);
                    MVL(gWallView, "setContentMode:", 2); // aspect fill, centered crop
                    MVL(gWallView, "setAutoresizingMask:", 18);
                    MVB(gWallView, "setClipsToBounds:", YES);
                    MVB(gWallView, "setOpaque:", YES);
                    MVB(gWallView, "setUserInteractionEnabled:", NO);
                    if (M(gWallView, "superview") != view) {
                        MV(gWallView, "removeFromSuperview");
                        MV1(view, "addSubview:", gWallView);
                    }
                    if (!rectEqual(MRect(gWallView, "frame"), of))
                        MVRect(gWallView, "setFrame:", of);
                    MVB(gWallView, "setHidden:", NO);
                    bringFrontIfNeeded(view, gWallView);
                }
                // Readability shade over the wallpaper, under the
                // cards: dark 0.28 / light 0.12 black.
                if (!gShadeView) {
                    gShadeView = M(CLS("UIView"), "alloc");
                    if (gShadeView) gShadeView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gShadeView, S("initWithFrame:"), of));
                }
                if (gShadeView) {
                    id shadeCls = CLS("UIColor");
                    id shadeColor = (shadeCls && responds(shadeCls, "colorWithRed:green:blue:alpha:"))
                        ? ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                            shadeCls, S("colorWithRed:green:blue:alpha:"),
                            0, 0, 0, dark ? 0.28 : 0.12)
                        : NULL;
                    if (shadeColor) MV1(gShadeView, "setBackgroundColor:", shadeColor);
                    MVL(gShadeView, "setAutoresizingMask:", 18);
                    MVB(gShadeView, "setOpaque:", NO);
                    MVB(gShadeView, "setUserInteractionEnabled:", NO);
                    if (M(gShadeView, "superview") != view) {
                        MV(gShadeView, "removeFromSuperview");
                        MV1(view, "addSubview:", gShadeView);
                    }
                    if (!rectEqual(MRect(gShadeView, "frame"), of))
                        MVRect(gShadeView, "setFrame:", of);
                    MVB(gShadeView, "setHidden:", NO);
                    bringFrontIfNeeded(view, gShadeView);
                }
                MVB(gOverlay, "setOpaque:", NO);
                MV1(gOverlay, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
            } else {
                // no decoded wallpaper (none set, or decode pending/
                // failed): solid placeholder, shade NEVER shown alone
        if (gWallView) MVB(gWallView, "setHidden:", YES);
                if (gShadeView) MVB(gShadeView, "setHidden:", YES);
                // off/none: opaque mode-aware background (dark
                // translucent-black / light pale white) fully
                // covers the native page underneath.
                MVB(gOverlay, "setOpaque:", YES);
                MV1(gOverlay, "setBackgroundColor:",
                    wallFile && phColor ? phColor
                        : placeholderColor(dark));
            }
            if (M(gOverlay, "superview") != view) {
                MV(gOverlay, "removeFromSuperview");
                MV1(view, "addSubview:", gOverlay);
            }
            if (!rectEqual(MRect(gOverlay, "frame"), of))
                MVRect(gOverlay, "setFrame:", of);
            MVB(gOverlay, "setHidden:", NO);
            resetViewVisual(gOverlay);
            MVB(gOverlay, "setUserInteractionEnabled:", YES);
            if (!gDragging) {
                MVB(gOverlay, "setScrollEnabled:", YES);
                for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++)
                    MVB(MAt(gPageViews, pi), "setScrollEnabled:", YES);
            }
            hideScrollIndicators(gOverlay);
            pinBounce(gOverlay, NO);
            for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++) {
                hideScrollIndicators(MAt(gPageViews, pi));
                pinBounce(MAt(gPageViews, pi), YES);
            }
            bringFrontIfNeeded(view, gOverlay);
            // rebuild only when data / width / header / dark / wallpaper
            // actually changed (scrolling & page switches never rebuild)
            if (!gGridBuilt || gBuiltWidth != bounds.size.width ||
                gBuiltHeight != bounds.size.height ||
                gBuiltTopPad != topPadForSize(bounds.size.width, bounds.size.height) ||
                gBuiltVersion != gDataVersion ||
                gBuiltDark != dark ||
                gBuiltLayout != gLayoutMode ||
                gBuiltWall != (wallImg != NULL) ||
                gBuiltBottomArea != gBottomArea ||
                gBuiltHeaderH != gHeaderHeight)
                buildGrid(bounds.size.width, bounds.size.height);
            // Entry: land on the home screen (gCurrentPage set on
            // re-entry / go-home); reset vertical scroll so the
            // first row is fully
            // visible instead of a half-clipped row. Wait for the
            // async scan so page views exist.
            if (gEntryResetScroll && !gDragging && gPages &&
                gScanState == 2 &&
                !(gOverlay && (MB(gOverlay, "isDragging") ||
                               MB(gOverlay, "isDecelerating")))) {
                for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++) {
                    id pv = MAt(gPageViews, pi);
                    hideScrollIndicators(pv);
                    if (pv && responds(pv, "setContentOffset:")) {
                        CGPoint topOff; topOff.x = 0; topOff.y = 0;
                        ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                            pv, S("setContentOffset:"), topOff);
                    }
                }
                if (responds(gOverlay, "setContentOffset:")) {
                    CGPoint pageOff;
                    pageOff.x = gCurrentPage * bounds.size.width;
                    pageOff.y = 0;
                    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                        gOverlay, S("setContentOffset:"), pageOff);
                }
                gEntryResetScroll = NO;
            }
            // v11.15: page frames are full-screen (v11.7); reassert
            // after host layout passes without clipping between
            // header and indicator.
            if (!gDragging) {
                for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++) {
                    id pv = MAt(gPageViews, pi);
                    if (!pv) continue;
                    CGRect pf2 = rectMake(pi * bounds.size.width, 0,
                                          bounds.size.width,
                                          bounds.size.height);
                    if (!rectEqual(MRect(pv, "frame"), pf2))
                        MVRect(pv, "setFrame:", pf2);
                }
            }
            // overlay's own header: add button left, title centered,
            // settings button right
            if (!gHeaderView) {
                gHeaderView = M(CLS("UIView"), "alloc");
                if (gHeaderView) {
                    gHeaderView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gHeaderView, S("initWithFrame:"),
                        rectMake(0, 0, bounds.size.width, gHeaderHeight)));
                }
            }
            if (gHeaderView) {
                // v11.15: transparent header, no solid block, no
                // gradient veil (v11.7). Never intercepts touches
                // (buttons are siblings).
                CGFloat fadeH = gHeaderHeight;
                MV1(gHeaderView, "setBackgroundColor:",
                    M(CLS("UIColor"), "clearColor"));
                MVB(gHeaderView, "setOpaque:", NO);
                MVB(gHeaderView, "setUserInteractionEnabled:", NO);
                // drop v11.11 blur if upgrading in-process
                id oldBlur = responds(gHeaderView, "viewWithTag:")
                    ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                        gHeaderView, S("viewWithTag:"), 9002) : NULL;
                if (oldBlur) MV(oldBlur, "removeFromSuperview");
                if (M(gHeaderView, "superview") != view) {
                    MV(gHeaderView, "removeFromSuperview");
                    MV1(view, "addSubview:", gHeaderView);
                }
                CGRect hf = rectMake(0, 0, bounds.size.width, fadeH);
                if (!rectEqual(MRect(gHeaderView, "frame"), hf))
                    MVRect(gHeaderView, "setFrame:", hf);
                {
                    // No center App label (removed per user request);
                    // header buttons keep mode-adaptive tint.
                    BOOL tDark = dark;
                    if (gSettingsBtn) MV1(gSettingsBtn, "setTintColor:",
                        M(CLS("UIColor"), tDark ? "whiteColor" : "blackColor"));
                    if (gAddBtn) MV1(gAddBtn, "setTintColor:",
                        M(CLS("UIColor"), tDark ? "whiteColor" : "blackColor"));
                }
                MVB(gHeaderView, "setHidden:", NO);
                bringFrontIfNeeded(view, gHeaderView);
            }
            if (gSettingsBtn) {
                if (M(gSettingsBtn, "superview") != view) {
                    MV(gSettingsBtn, "removeFromSuperview");
                    MV1(view, "addSubview:", gSettingsBtn);
                }
                CGRect sf = rectMake(bounds.size.width - 60, safeTop + 2, 44, 44);
                if (!rectEqual(MRect(gSettingsBtn, "frame"), sf))
                    MVRect(gSettingsBtn, "setFrame:", sf);
                // top-right gear; hidden only while jiggling
                MVB(gSettingsBtn, "setHidden:", gJiggleMode);
                resetViewVisual(gSettingsBtn);
                MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
                bringFrontIfNeeded(view, gSettingsBtn);
            }
            if (gAddBtn) {
                if (M(gAddBtn, "superview") != view) {
                    MV(gAddBtn, "removeFromSuperview");
                    MV1(view, "addSubview:", gAddBtn);
                }
                CGRect af = rectMake(16, safeTop + 2, 44, 44);
                if (!rectEqual(MRect(gAddBtn, "frame"), af))
                    MVRect(gAddBtn, "setFrame:", af);
                MVB(gAddBtn, "setHidden:", gJiggleMode);
                resetViewVisual(gAddBtn);
                MVB(gAddBtn, "setUserInteractionEnabled:", YES);
                bringFrontIfNeeded(view, gAddBtn);
                applyNavLayout();
            }
            // Current page from overlay offset + lock/house/dot
            // indicator. Skipped while an entry/go-home landing is
            // pending: the stale offset would overwrite the home
            // page before the entry block below applies it.
            if (gOverlay && bounds.size.width > 0 && !gEntryResetScroll) {
                // Only trust the offset when the grid was built at
                // this exact width and the offset sits on a page
                // boundary. Mid-rotation the paging scroll view
                // snaps the old offset to the nearest NEW page
                // (sub-screen offset 2x390 snapped to 1x844 =
                // home), and deriving the page from it jumped
                // the sub-screen home in landscape. Otherwise
                // keep gCurrentPage and re-snap the offset to it.
                CGFloat ox = MRect(gOverlay, "bounds").origin.x;
                CGFloat ratio = ox / bounds.size.width;
                NSInteger pg = (NSInteger)(ratio + 0.5);
                CGFloat drift = ratio - (CGFloat)pg;
                if (drift < 0) drift = -drift;
                NSInteger effPages = effectivePageCount();
                if (gGridBuilt && gBuiltWidth == bounds.size.width &&
                    drift < 0.02) {
                    if (pg < 0) pg = 0;
                    if (pg > effPages - 1) pg = effPages - 1;
                    gCurrentPage = pg;
                } else if (!gDragging &&
                           !(gBuiltWidth == bounds.size.width &&
                             (MB(gOverlay, "isDragging") ||
                              MB(gOverlay, "isDecelerating"))) &&
                           responds(gOverlay, "setContentOffset:")) {
                    // Never yank the offset mid-swipe: gDragging is
                    // icon drag, not scroll drag, so a refresh
                    // landing during paging deceleration used to
                    // cancel the native paging animation here --
                    // the swipe hitched and could rest between
                    // screens. Rotation (width mismatch) still
                    // re-snaps; a settled off-boundary offset is
                    // caught by the end-of-scroll snap below.
                    NSInteger keep = gCurrentPage;
                    if (keep < 0) keep = 0;
                    if (keep > effPages - 1) keep = effPages - 1;
                    gCurrentPage = keep;
                    CGPoint snap; snap.x = keep * bounds.size.width;
                    snap.y = 0;
                    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                        gOverlay, S("setContentOffset:"), snap);
                }
            }
            updatePageIndicator();
            // A dim panel left visible across a size change (rotation
            // in guest/background, where our hooks never fired) has a
            // stale frame: its panel can sit off-screen while the dim
            // covers the page (grey, clicks dead). Close it instead
            // of re-fronting it. Same-size panels stay untouched.
            {
                id dims[3] = {gSettingsView, gMenuView, gFolderView};
                for (int di = 0; di < 3; di++) {
                    id dim = dims[di];
                    if (!dim || MB(dim, "isHidden")) continue;
                    // Privacy password/auth panels are rebuilt at
                    // the right frame on restore; closing them here
                    // stranded the pending action with no panel.
                    if ((dim == gSettingsView || dim == gMenuView) &&
                        (gPrivacyPending || gPrivacyAuthBusy ||
                         gPrivacySettingsHiddenForAuth)) continue;
                    if (dim == gSettingsView &&
                        privacyRestoreWindowActive()) continue;
                    CGRect df = MRect(dim, "frame");
                    if (df.size.width != bounds.size.width ||
                        df.size.height != bounds.size.height) {
                        MVB(dim, "setHidden:", YES);
                        MVB(dim, "setUserInteractionEnabled:", YES);
                        resetViewVisual(dim);
                        if (dim == gMenuView) {
                            gLongMenuShown = NO;
                            if (gRenameField)
                                MV(gRenameField, "resignFirstResponder");
                        }
                        if (dim == gFolderView && gFolderOpenId) {
                            MV(gFolderOpenId, "release");
                            gFolderOpenId = NULL;
                        }
                    }
                }
                if (gGridAddToast && !MB(gGridAddToast, "isHidden")) {
                    CGRect tf = MRect(gGridAddToast, "frame");
                    if (tf.origin.y > bounds.size.height ||
                        tf.origin.x + tf.size.width < 0 ||
                        tf.origin.x > bounds.size.width)
                        MVB(gGridAddToast, "setHidden:", YES);
                }
            }
            if (gSettingsView && !MB(gSettingsView, "isHidden"))
                bringFrontIfNeeded(view, gSettingsView);
            if (gMenuView && !MB(gMenuView, "isHidden"))
                bringFrontIfNeeded(view, gMenuView);
            if (gFolderView && !MB(gFolderView, "isHidden"))
                bringFrontIfNeeded(view, gFolderView);
            if (gGridAddToast && !MB(gGridAddToast, "isHidden"))
                bringFrontIfNeeded(view, gGridAddToast);
            restoreTabBarIfNeeded(); // bottom bar must survive us
            // v11.10: residue cleanup / gesture re-enable removed
        }
    } else {
        // grid off (or unknown page): hide overlay, keep only the small
        // settings entry at top, clear of host corner buttons.
        // Menu/folder/toast/jiggle/drag must not linger over the
        // native page; settings stays so the grid can be re-enabled.
        cancelTransientState(NO);
        closeStaleDims(bounds);
        applyNavLayout();
        if (gOverlay) MVB(gOverlay, "setHidden:", YES);
        if (gWallView) MVB(gWallView, "setHidden:", YES);
        if (gShadeView) MVB(gShadeView, "setHidden:", YES);
        if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
        if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
        hidePageIndicator();
        if (gSettingsBtn) {
            if (M(gSettingsBtn, "superview") != view) {
                MV(gSettingsBtn, "removeFromSuperview");
                MV1(view, "addSubview:", gSettingsBtn);
            }
            // Grid off: native toolbar pills are at safeTop, 44pt
            // tall; gear shares that top edge/center line.
            CGRect sf = rectMake(bounds.size.width / 2 + 20, safeTop, 44, 44);
            if (!rectEqual(MRect(gSettingsBtn, "frame"), sf))
                MVRect(gSettingsBtn, "setFrame:", sf);
            MVB(gSettingsBtn, "setHidden:", NO);
            resetViewVisual(gSettingsBtn);
            MV1(gSettingsBtn, "setTintColor:",
                M(CLS("UIColor"), "labelColor"));
            MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
            bringFrontIfNeeded(view, gSettingsBtn);
        }
    }
    // Running dots: sync on App-page refresh (returning from a
    // guest / card deck / kill-all). Throttled inside; also one
    // delayed re-check so a state change landing just after this
    // refresh (deck dismissal animation) still shows promptly.
    if (gWasOnApps) {
        // Mid-swipe refresh: skip the immediate inventory
        // rescan; the delayed tick below defers itself until
        // the scroll settles and then syncs the dots.
        if (!gridScrolling()) updateRunningDots();
        if (!gRunningDotsDelayed) {
            gRunningDotsDelayed = YES;
            dispatch_after_f(dispatch_time(0, 600000000LL), &_dispatch_main_q,
                             NULL, runningDotsDelayedTick);
        }
    }
    gRefreshing = NO;
}


// v11.4: no implicit animations on show/hide/reorder (fade = flash)
static double gLastRefreshAt = 0;
static void refresh(void) {
    gLastRefreshAt = nowSeconds();
    // A refresh requested from inside refreshInner (tab hook during
    // rebuild, dragEnd inside hideAll) used to be dropped, leaving
    // stale hidden/alpha state until the next appearance. Rerun
    // once (capped) when that happens.
    for (int pass = 0; pass < 3; pass++) {
        gRefreshPending = NO;
        id txn = CLS("CATransaction");
        BOOL wrapped = txn && responds(txn, "begin") &&
                       responds(txn, "setDisableActions:") &&
                       responds(txn, "commit");
        if (wrapped) {
            MV(txn, "begin");
            MVB(txn, "setDisableActions:", YES);
        }
        refreshInner();
        if (wrapped) MV(txn, "commit");
        if (!gRefreshPending) break;
    }
    gRefreshPending = NO;
    // Gear assert arm: only with App-page evidence (known Apps,
    // willAppear assume, or the cold-start cover window), and
    // never from inside the assert callback itself (it owns the
    // retry budget; re-arming here would make it unbounded).
    if (!gChromeAssertInCallback && !settingsGearOnScreen() &&
        (gLastKnownState == 1 || gAssumeApps ||
         (gInstallTime > 0 && nowSeconds() - gInstallTime < 3.0)))
        scheduleChromeAssert();
}

// ---- v6: page-switch sensing via swizzle (no timer polling) ----
static IMP origViewDidAppear = NULL;
static IMP origViewWillAppear = NULL;
static IMP origSetSelectedIndex = NULL;
static IMP origTabBarSetSelectedItem = NULL;
static IMP origSetSelectedVC = NULL;
static IMP origViewDidLayout = NULL;
static IMP origWillTransition = NULL;
static IMP origTraitChange = NULL;
// Coalesce async refresh requests: several hooks (trait change,
// tab-hook trailing re-assert) can queue in the same runloop turn;
// one refresh at the end of the turn sees the final state.
static BOOL gScheduleRefreshPending = NO;
static void refreshCallback(void *ctx) {
    (void)ctx;
    gScheduleRefreshPending = NO;
    refresh();
}
static void scheduleRefresh(void) {
    if (gScheduleRefreshPending) return;
    gScheduleRefreshPending = YES;
    dispatch_async_f(&_dispatch_main_q, NULL, refreshCallback);
}
// Landscape -> portrait return could leave the grid built at a
// stale intermediate size (portrait width x landscape height):
// the overlay/wallpaper covered only the top half and the native
// list showed below. The one delayed refresh after
// viewWillTransition can land mid-transition (or be gated off by
// a still-foreground guest), and the final layout pass is gated
// on host-VC identity / superview equality, so nothing ever
// re-asserted the final size. Detect the stale size directly
// (overlay frame / built size / superview vs window) and retry
// refresh a few times until it matches; refresh itself still
// gates off while a guest is foreground, so retries simply wait
// out the guest return.
static BOOL gRotationAssertPending = NO;
static NSInteger gRotationAssertLeft = 0;
static BOOL overlaySizeStale(void) {
    if (!gEnabled || gAddFlowHidden || !gOverlay) return NO;
    id sup = M(gOverlay, "superview");
    id win = M(gOverlay, "window");
    if (!sup || !win) return NO;
    CGRect sb = MRect(sup, "bounds");
    CGSize eff = effectiveHostSize(sup);
    CGRect wb = rectMake(0, 0, eff.width, eff.height);
    CGRect of = MRect(gOverlay, "frame");
    if (sb.size.width <= 0 || sb.size.height <= 0 ||
        wb.size.width <= 0 || wb.size.height <= 0) return NO;
    // Judge against the WINDOW, not the superview: when the
    // whole host chain kept the landscape height, overlay and
    // built size matched the stale superview and only the
    // origin test below could catch it -- and that test
    // converted FRAME instead of BOUNDS, double-applying the
    // origin so it silently failed after a video return.
    // Built at the wrong size is stale even while hidden (guest
    // foreground / other tab): returning NO here killed the
    // assert chain, and nothing re-armed it after uprighting.
    if (gGridBuilt && (gBuiltWidth != wb.size.width ||
                       gBuiltHeight != wb.size.height)) return YES;
    if (MB(gOverlay, "isHidden")) return NO;
    if (!rectEqual(of, rectMake(0, 0, wb.size.width, wb.size.height)))
        return YES;
    if (sb.size.width != wb.size.width ||
        sb.size.height != wb.size.height) return YES;
    return NO;
}
static void rotationAssertCallback(void *ctx);
static void scheduleRotationAssert(void) {
    // Re-arming extends the budget instead of being dropped:
    // the old 8x0.35s chain expired while the landscape guest
    // was still foreground / the phone not yet upright, and
    // nothing re-armed it afterwards. dispatch_after on the
    // main queue also fires in common runloop modes, unlike
    // performSelector:afterDelay: (default mode only).
    // First check runs on the NEXT main-queue turn, not 0.35s
    // later: after uprighting, the status bar / safe area flip
    // to portrait a frame or two after the layout pass, and a
    // fixed 0.35s first retry left the icons visibly parked on
    // the right half until it fired (user report). Fast early
    // retries below catch that flip as soon as it lands.
    gRotationAssertLeft = 48;
    if (gRotationAssertPending) return;
    gRotationAssertPending = YES;
    dispatch_async_f(&_dispatch_main_q, NULL, rotationAssertCallback);
}
static void rotationAssertCallback(void *ctx) {
    (void)ctx;
    gRotationAssertPending = NO;
    if (!overlaySizeStale()) {
        // Not stale YET is not settled: right after uprighting
        // the status bar can still report landscape for a frame
        // or two, matching the landscape-built grid. Keep the
        // fast checks going briefly so the flip is caught the
        // moment it lands instead of ending the chain here.
        if (gRotationAssertLeft > 40) {
            gRotationAssertLeft--;
            gRotationAssertPending = YES;
            dispatch_after_f(dispatch_time(0, 50000000LL),
                             &_dispatch_main_q, NULL,
                             rotationAssertCallback);
        }
        return;
    }
    refresh();
    if (!overlaySizeStale()) return;
    if (--gRotationAssertLeft <= 0) return;
    // 50ms retries for the first ~0.4s (status-bar / scene
    // orientation settling), then the old 0.35s cadence for
    // the long guest-foreground wait. Total budget ~14s.
    long long delay = gRotationAssertLeft > 40 ? 50000000LL
                                               : 350000000LL;
    gRotationAssertPending = YES;
    dispatch_after_f(dispatch_time(0, delay), &_dispatch_main_q,
                     NULL, rotationAssertCallback);
}
static void helperRotationAssert(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    rotationAssertCallback(NULL);
}
static BOOL isSelectedTabVC(id vc) {
    if (!vc) return NO;
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (!tbc) return NO;
    id selVC = M(tbc, "selectedViewController");
    if (!selVC) return NO;
    if (vc == selVC) return YES;
    id top = M(selVC, "topViewController");
    if (top && vc == top) return YES;
    id children = M(selVC, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++)
        if (MAt(children, i) == vc) return YES;
    if (top) {
        id tc = M(top, "childViewControllers");
        for (NSUInteger i = 0; i < MCount(tc); i++)
            if (MAt(tc, i) == vc) return YES;
    }
    return NO;
}
// v11.12: hooks fire for EVERY VC in the process, including guest
// app VCs (same process in LiveContainer). Reacting to guest
// appearances with a full host refresh is what disturbed guest
// foreground/background multitask. Only host tab VCs count.
static BOOL isHostTabVC(id vc) {
    if (!vc) return NO;
    if (isKind(vc, "UITabBarController")) return YES;
    if (isSelectedTabVC(vc)) return YES;
    id t = M(vc, "title");
    if (!t) t = M(M(vc, "navigationItem"), "title");
    return isAppTitle(t);
}

// ---- add-flow auto-restore ----
// Tapping "+" temp-hides the grid and triggers the host's add
// menu/picker. The old restore relied solely on the App VC's
// viewDidAppear firing with pageState()==1; in practice the
// document picker / install flow often returns without that
// exact combination, leaving the user on the original page
// having to toggle the grid switch. Now several signals end
// the flow: App VC re-appearing, the presented picker/menu
// going away (polled), the app count changing, switching tabs,
// or a long timeout. Finishing rescans so the new app shows.
static BOOL addFlowPresentedActive(void) {
    id starts[3];
    starts[0] = rootVC();
    id root = starts[0];
    id tbc = root ? findTabBarController(root, 0) : NULL;
    starts[1] = tbc ? M(tbc, "selectedViewController") : NULL;
    starts[2] = starts[1] ? M(starts[1], "topViewController") : NULL;
    for (int i = 0; i < 3; i++) {
        id vc = starts[i];
        for (int depth = 0; vc && depth < 8; depth++) {
            id presented = M(vc, "presentedViewController");
            if (!presented) break;
            if (!MB(presented, "isBeingDismissed")) return YES;
            vc = presented;
        }
    }
    return NO;
}
static void finishAddFlow(void) {
    if (!gAddFlowHidden) return;
    gAddFlowHidden = NO;
    gAddFlowSeenPresented = NO;
    gAddFlowQuietChecks = 0;
    gAddFlowStart = 0;
    if (!gEnabled) { refresh(); return; }
    rescanApps(); // pick up the newly added app
    refresh();    // cover the App page with the grid again
    // Install may still be finishing when the picker closes;
    // one delayed rescan catches the completed bundle.
    cancelDelayed("addFlowRescan:");
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("addFlowRescan:"), NULL, 2.0);
}
static void scheduleAddFlowCheck(void) {
    if (!gAddFlowHidden || !gHelper) return;
    // A poll timer lost to backgrounding must not wedge the flag
    // (grid temp-hidden forever): re-arm if the arm is stale.
    if (gAddFlowCheckScheduled &&
        nowSeconds() - gAddFlowCheckAt <= 2.0) return;
    cancelDelayed("addFlowCheck:");
    if (!responds(gHelper, "performSelector:withObject:afterDelay:")) return;
    gAddFlowCheckScheduled = YES;
    gAddFlowCheckAt = nowSeconds();
    ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
        gHelper, S("performSelector:withObject:afterDelay:"),
        S("addFlowCheck:"), NULL, 0.4);
}
static void helperAddFlowRescan(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gEnabled || gAddFlowHidden) return;
    if (pageState() == 1 && !guestForegroundActive()) {
        // In-place replace moves bundle stamps, so the cheap
        // gate still lets the full scan through when needed.
        rescanAppsOnEntry();
        refresh();
    }
}
static void helperAddFlowCheck(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    gAddFlowCheckScheduled = NO;
    if (!gAddFlowHidden) return;
    if (!gEnabled) { gAddFlowHidden = NO; refresh(); return; }
    NSInteger state = pageState();
    if (state == 0) { // switched tab: flow over, grid back on return
        gAddFlowHidden = NO;
        gAddFlowSeenPresented = NO;
        refresh();
        return;
    }
    if (addFlowPresentedActive()) {
        gAddFlowSeenPresented = YES;
        gAddFlowQuietChecks = 0;
        scheduleAddFlowCheck();
        return;
    }
    double elapsed = gAddFlowStart > 0 ? nowSeconds() - gAddFlowStart : 0;
    if (gAddFlowSeenPresented) {
        // Picker/menu dismissed. Two quiet checks (~0.8s) let a
        // follow-up install alert present before we cover again.
        if (++gAddFlowQuietChecks >= 2) { finishAddFlow(); return; }
        scheduleAddFlowCheck();
        return;
    }
    if (elapsed > 1.0 && appsCountChanged()) {
        // No modal was ever seen (inline menu) but a new app
        // landed on disk: flow is done once count is stable.
        if (++gAddFlowQuietChecks >= 3) { finishAddFlow(); return; }
        scheduleAddFlowCheck();
        return;
    }
    gAddFlowQuietChecks = 0;
    if (elapsed > 90.0 && state == 1) { finishAddFlow(); return; }
    scheduleAddFlowCheck();
}
static void appearedCallback(void *ctx) {
    id vc = (id)ctx;
    // Add flow finished: App page VC re-appeared (picker/menu dismissed)
    // -> restore grid and rescan so the newly added app shows.
    // Host installer / picker dismissed over the App page: the
    // bundle may have been replaced in place. Rescan (throttled);
    // signature compare in scanDone decides rebuild vs keep.
    if (!gAddFlowHidden && pageState() == 1 &&
        !guestForegroundActive())
        rescanAppsOnEntry();
    if (gAddFlowHidden && !addFlowPresentedActive() &&
        (isSelectedTabVC(vc) || isHostTabVC(vc) || pageState() == 1)) {
        finishAddFlow();
    } else if (gAddFlowHidden) {
        scheduleAddFlowCheck();
    }
    if (vc) MV(vc, "release");
    // viewWillAppear already refreshed synchronously for this
    // entry (anti-flash cover). Re-running the full refresh in
    // viewDidAppear, inside the entry transition, is duplicate
    // main-thread work on the entry frame; queue the re-assert
    // for the next runloop turn instead (coalesced), so the
    // final state is still verified after the first frame.
    double now = nowSeconds();
    if (now > 0 && gLastRefreshAt > 0 && now - gLastRefreshAt < 0.12 &&
        gOverlay && !MB(gOverlay, "isHidden"))
        scheduleRefresh();
    else
        refresh();
    if (overlaySizeStale()) scheduleRotationAssert();
}
// First-appearance synchronous install (see hookViewWillAppear).
// Runs the exact same installCallback the async constructor pass
// runs; that pass remains as fallback and is idempotent. The
// host check happens here, on the main thread with UIKit up,
// not in the dyld constructor.
static BOOL ensureInstalled(void) {
    if (gInstallDone) return YES;
    if (gNotHost) return NO;
    if (!isHost()) { gNotHost = YES; return NO; }
    installCallback(NULL); // sets gInstallDone before refreshing
    return gInstallDone;
}
static void hookViewDidAppear(id self, SEL cmd, BOOL animated) {
    if (origViewDidAppear)
        ((void (*)(id, SEL, BOOL))origViewDidAppear)(self, cmd, animated);
    if (!ensureInstalled()) return; // guest process: pass through
    if (!isHostTabVC(self)) return; // guest VC: zero interference
    // v11.4: synchronous (was dispatch_async = one exposed frame)
    appearedCallback(retain(self));
}
static void hookViewWillAppear(id self, SEL cmd, BOOL animated) {
    if (origViewWillAppear)
        ((void (*)(id, SEL, BOOL))origViewWillAppear)(self, cmd, animated);
    // Cold start: the fused constructor only arms these hooks and
    // queues the full install on the main queue, which can land
    // after the host's first frame -- the native App page shows
    // for a beat, then the grid covers it (user flash report).
    // Complete the install synchronously on the FIRST appearance
    // of any VC (root hosting VC included, before the host-tab
    // gate below), still inside the same runloop turn, so the
    // cover + simple-mode dock hiding are in place before the
    // first frame commits. Guest processes fail isHost() once
    // and the hooks stay pass-through.
    if (!ensureInstalled()) return;
    // v11.12: guest VC appearances must not trigger host refresh /
    // cover logic (that churn disturbed background multitask).
    if (!gEnabled) return;
    if (!isHostTabVC(self)) return;
    if (gAddFlowHidden) {
        // App page coming back (picker dismissing): poll will
        // restore the grid as soon as the modal is gone.
        scheduleAddFlowCheck();
        return;
    }
    // v11.4 anti-flash on the host App page itself: cover before
    // its first frame; assume Apps if pageState cannot tell yet.
    id t = M(self, "title");
    if (!t) t = M(M(self, "navigationItem"), "title");
    if (isAppTitle(t) || isSelectedTabVC(self)) gAssumeApps = YES;
    refresh(); // gated off while a guest window is foreground
}
// Host gate for the tab hooks: they are swizzled on the UIKit
// classes, so a guest app's own tab controller / tab bar (same
// process) also fired a full host refresh. Only the host tab
// controller (the one under the key window's root) counts. When
// no host tab controller can be found yet (early boot), keep the
// old behavior and refresh -- missing the first cover is worse.
static id hostTabBarController(void) {
    id root = rootVC();
    return root ? findTabBarController(root, 0) : NULL;
}
// One user tab switch drives up to five selection paths (selected
// VC, index, tab item, delegate, button actions -- see
// applyHostTabIndex), each hook refreshing synchronously. Keep the
// first refresh synchronous (anti-flash), skip repeats that land
// on the same selection within 50ms, and queue one trailing async
// refresh so the final state is always re-asserted even if the
// host binding reverted and re-set the selection in between.
static double gTabRefreshAt = 0;
static id gTabRefreshSelVC = NULL; // borrowed, compare only
static NSInteger gTabRefreshSelIdx = -1;
static void tabHookRefresh(id tbc) {
    id selVC = tbc ? M(tbc, "selectedViewController") : NULL;
    NSInteger selIdx = (tbc && responds(tbc, "selectedIndex"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(tbc, S("selectedIndex"))
        : -1;
    double now = nowSeconds();
    if (now > 0 && gTabRefreshAt > 0 && now - gTabRefreshAt < 0.05 &&
        selVC == gTabRefreshSelVC && selIdx == gTabRefreshSelIdx) {
        scheduleRefresh(); // trailing re-assert, coalesced
        return;
    }
    gTabRefreshAt = now;
    gTabRefreshSelVC = selVC;
    gTabRefreshSelIdx = selIdx;
    refresh(); // v11.4 synchronous, no exposed frame
}
static void hookSetSelectedIndex(id self, SEL cmd, NSUInteger idx) {
    if (origSetSelectedIndex)
        ((void (*)(id, SEL, NSUInteger))origSetSelectedIndex)(self, cmd, idx);
    id tbc = hostTabBarController();
    if (tbc && self != tbc) return; // guest tab controller
    tabHookRefresh(tbc ? tbc : self);
}
static void hookSetSelectedVC(id self, SEL cmd, id vc) {
    if (origSetSelectedVC)
        ((void (*)(id, SEL, id))origSetSelectedVC)(self, cmd, vc);
    id tbc = hostTabBarController();
    if (tbc && self != tbc) return; // guest tab controller
    tabHookRefresh(tbc ? tbc : self);
}
static void hookTabBarSetSelectedItem(id self, SEL cmd, id item) {
    if (origTabBarSetSelectedItem)
        ((void (*)(id, SEL, id))origTabBarSetSelectedItem)(self, cmd, item);
    id tbc = hostTabBarController();
    id tb = tbc ? M(tbc, "tabBar") : NULL;
    if (tb && self != tb) return; // guest tab bar
    tabHookRefresh(tbc);
}
// v11.12: layout hook is now rotation-only and host-only. Removed:
// 0.5s coexist window scans, hidden-overlay recovery refreshes and
// bringToFront z-order re-assertion -- all fired during guest
// foreground/background switches and fought the multitask dock.
static void hookViewDidLayout(id self, SEL cmd) {
    if (origViewDidLayout)
        ((void (*)(id, SEL))origViewDidLayout)(self, cmd);
    if (!gEnabled || gAddFlowHidden || gRefreshing || !gOverlay) return;
    if (MB(gOverlay, "isHidden")) {
        if (!gRotationAssertPending && overlaySizeStale())
            scheduleRotationAssert();
        return;
    }
    // Final rotation layout can land on a VC that fails the
    // host/superview gates below; a stale overlay size is direct
    // evidence a re-assert is needed regardless of which VC laid
    // out. Refresh SYNCHRONOUSLY in this layout pass: deferring
    // to the assert timer left the icons parked on the right
    // half after uprighting until the timer fired (user
    // report). refresh() reentrancy is guarded (gRefreshing
    // checked above, set inside refreshInner), and it keeps
    // its own guest-foreground gate; with a guest foreground
    // the assert chain waits the return out instead.
    // Cheap pre-gate: this hook fires for every VC layout pass
    // in the process. When the built size already matches the
    // window and the overlay frame is exact, overlaySizeStale's
    // scene/effective-size walk can only say NO -- except the
    // stuck-landscape case (device upright, grid built wide),
    // which the device-orientation check below keeps on the
    // full path. Everything else falls through to the cheap
    // superview-size verdict under this block.
    BOOL sizeMayBeStale = YES;
    if (gGridBuilt && !gRotationAssertPending) {
        id win = M(gOverlay, "window");
        CGRect wb = win ? MRect(win, "bounds") : rectMake(0, 0, 0, 0);
        id dev = M(CLS("UIDevice"), "currentDevice");
        NSInteger devOrient = (dev && responds(dev, "orientation"))
            ? ((NSInteger (*)(id, SEL))objc_msgSend)(dev, S("orientation")) : 0;
        BOOL uprightWide = (devOrient == 1 || devOrient == 2) &&
                           gBuiltWidth > gBuiltHeight;
        if (!uprightWide && wb.size.width > 0 &&
            wb.size.width == gBuiltWidth &&
            wb.size.height == gBuiltHeight &&
            rectEqual(MRect(gOverlay, "frame"),
                      rectMake(0, 0, wb.size.width, wb.size.height)))
            sizeMayBeStale = NO;
    }
    if (sizeMayBeStale && overlaySizeStale()) {
        // Throttle the synchronous path: if the size verdict is
        // temporarily unfixable (orientation signals still
        // settling), layout passes must not spin refresh in a
        // self-sustaining loop. First pass is immediate; repeats
        // inside 0.25s fall back to the assert chain.
        static double lastImmediateAt = 0;
        double now = nowSeconds();
        if (guestForegroundActive() ||
            (now > 0 && lastImmediateAt > 0 &&
             now - lastImmediateAt < 0.25)) {
            if (!gRotationAssertPending) scheduleRotationAssert();
            return;
        }
        lastImmediateAt = now;
        armRotationGuard(); // hold page across the relayout
        cancelTransientState(YES); // drag/jiggle/panels
        refresh();
        if (overlaySizeStale()) scheduleRotationAssert();
        return;
    }
    // Cheap size verdict first: this hook fires for every VC
    // layout pass in the process, including passes triggered
    // while scrolling the App page. When the overlay's host
    // view still matches the built size there is nothing to
    // do, so skip the host-identity walk and the guest
    // scene/window scan entirely; they only gate the refresh
    // below, which a size change is required to reach.
    id view = M(self, "view");
    if (!view || M(gOverlay, "superview") != view) return;
    CGRect vb = MRect(view, "bounds");
    if (!(vb.size.width > 0 && vb.size.height > 0 && gGridBuilt &&
          (vb.size.width != gBuiltWidth ||
           vb.size.height != gBuiltHeight)))
        return;
    if (!isHostTabVC(self)) return; // guest layout: do nothing
    if (guestForegroundActive()) return;
    // rotation: bounds changed -> full relayout at new size
    if (vb.size.width > 0 && vb.size.height > 0 && gGridBuilt &&
        (vb.size.width != gBuiltWidth || vb.size.height != gBuiltHeight)) {
        armRotationGuard(); // hold page across the relayout
        cancelTransientState(YES); // drag/jiggle/panels
        refresh();
    }
}
// Appearance (dark/light) switched while staying on the page:
// nothing else fires (no appear/layout change), so the grid kept
// the old mode's card/text colors until the next tab switch.
// Listen for the trait change and refresh; the built-dark check
// in refreshInner rebuilds cards only when the mode truly flipped.
static void hookTraitChange(id self, SEL cmd, id prev) {
    if (origTraitChange)
        ((void (*)(id, SEL, id))origTraitChange)(self, cmd, prev);
    if (!isHostTabVC(self)) return; // guest VC: zero interference
    NSInteger prevStyle = (prev && responds(prev, "userInterfaceStyle"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(prev, S("userInterfaceStyle")) : 0;
    id tc = M(self, "traitCollection");
    NSInteger curStyle = (tc && responds(tc, "userInterfaceStyle"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(tc, S("userInterfaceStyle")) : 0;
    if (prevStyle == curStyle) return;
    // Async: let the new traits finish propagating to the overlay
    // subtree before reading isDarkMode in refresh.
    scheduleRefresh();
}
// v11.6 rotation: cancel drag up front, relayout once the new
// size has landed (layout hook above also catches the change).
static void hookWillTransition(id self, SEL cmd, CGSize size, id coordinator) {
    if (origWillTransition)
        ((void (*)(id, SEL, CGSize, id))origWillTransition)(self, cmd, size, coordinator);
    if (!gEnabled || gAddFlowHidden) return;
    // Capture the page BEFORE the size change snaps the paging
    // offset: this is the earliest rotation signal, ahead of
    // layout/scroll-delegate callbacks at the new width.
    armRotationGuard();
    // Even if this VC fails the host identity gate (SwiftUI child,
    // guest surface), arm the size assert: it only refreshes if
    // the overlay ends up stale-sized, and refresh gates off
    // while a guest is foreground.
    scheduleRotationAssert();
    if (!isHostTabVC(self)) return; // guest rotation: do nothing else
    cancelTransientState(YES); // drag/jiggle/panels
    cancelDelayed("installGrid:");
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("installGrid:"), NULL, 0.35);
}
static void swizzleOne(const char *clsName, const char *selName, IMP hook, IMP *origOut) {
    if (*origOut) return; // already swizzled (early appearance arm)
    Class cls = objc_getClass(clsName);
    if (!cls) return;
    Method m = class_getInstanceMethod(cls, S(selName));
    if (!m) return;
    *origOut = method_getImplementation(m);
    if (*origOut && *origOut != hook)
        method_setImplementation(m, hook);
}
static void installSwizzles(void) {
    if (gSwizzled) return;
    gSwizzled = YES;
    swizzleOne("UIViewController", "viewDidAppear:",
               (IMP)hookViewDidAppear, &origViewDidAppear);
    swizzleOne("UIViewController", "viewWillAppear:",
               (IMP)hookViewWillAppear, &origViewWillAppear);
    swizzleOne("UITabBarController", "setSelectedIndex:",
               (IMP)hookSetSelectedIndex, &origSetSelectedIndex);
    swizzleOne("UITabBar", "setSelectedItem:",
               (IMP)hookTabBarSetSelectedItem, &origTabBarSetSelectedItem);
    swizzleOne("UITabBarController", "setSelectedViewController:",
               (IMP)hookSetSelectedVC, &origSetSelectedVC);
    swizzleOne("UIViewController", "viewDidLayoutSubviews",
               (IMP)hookViewDidLayout, &origViewDidLayout);
    swizzleOne("UIViewController", "viewWillTransitionToSize:withTransitionCoordinator:",
               (IMP)hookWillTransition, &origWillTransition);
    swizzleOne("UIViewController", "traitCollectionDidChange:",
               (IMP)hookTraitChange, &origTraitChange);
}
// Constructor-time arm (fused build): ONLY the two appearance
// hooks, synchronously, so the first host appearance can
// complete the install before the first frame commits. No
// helper class, no observers, no file IO, no refresh here --
// the full sync install in the fused image crashed on launch
// historically, and this stays far below that surface. If
// UIKit is not up yet the class lookup fails, nothing is
// armed, and the async install pass behaves as before.
static void armAppearanceHooksEarly(void) {
    swizzleOne("UIViewController", "viewWillAppear:",
               (IMP)hookViewWillAppear, &origViewWillAppear);
    swizzleOne("UIViewController", "viewDidAppear:",
               (IMP)hookViewDidAppear, &origViewDidAppear);
}

// ---- plugin-view identification ----
static BOOL isPluginView(id v) {
    return v && (v == gOverlay ||
                 v == gWallView || v == gShadeView ||
                 v == gHeaderView || v == gSettingsBtn || v == gAddBtn ||
                 v == gSettingsView || v == gMenuView || v == gFolderView ||
                 v == gPageIndicator ||
                 v == gGridAddToast ||
                 v == gDragSnapshot ||
                 v == gJiggleDoneBtn);
}
// ---- in-grid add: file picker + silent host install ----
// Tapping "+" no longer temp-hides the grid or triggers the
// original page's add menu. The document picker is presented
// over the grid (grid stays attached/visible underneath), the
// picked IPA is copied out of its security scope, then installed
// silently with the same host interfaces the source-page plugin
// verified on device: host extract() C symbol + LCAppInfo
// patchExecAndSignIfNeed... (unpack, replace in place keeping
// LCAppInfo.plist settings/dataUUID, patch + sign with the host
// certificate, rollback on signing failure). If those are
// missing, fall back to InstallAppNotification {url: fileURL}
// (upstream install entry) and poll for completion. Never jumps
// to the original page; a bottom toast shows progress/result and
// the grid rescans when done.
static BOOL gGridAddBusy = NO;
static NSInteger gGridAddToastGen = 0;
static NSInteger gGridAddToastFadingGen = 0;
static id gGAWorkDir = NULL, gGAIPA = NULL, gGATarget = NULL;
static id gGABackup = NULL, gGAName = NULL, gGABundle = NULL;
static id gGAVersion = NULL;
static NSInteger gGAPollCount = 0;
static NSInteger gGAStage = 0; // 1 signing, 2 notify fallback
static double gGAStart = 0;
static id gGAInitialVersion = NULL;
static NSUInteger gGAInitialCount = 0;
// Disk snapshot taken just before handing the IPA to the host
// installer: .app entry -> dir/Info.plist/LCAppInfo.plist stamps.
// Completion is judged against this private baseline only. The
// old check compared the disk count with gKnownAppCount, but the
// entry rescan that runs when the host install UI dismisses
// rewrites gKnownAppCount to the NEW count before the next 2s
// poll tick, so the poll never saw a change: gGridAddBusy stayed
// YES (toast stuck, "+" rejected) until the 300s timeout. A
// same-count reinstall/update never changed the count at all.
static id gGAInitialApps = NULL;
static id gGALastApps = NULL;
static void gaClearSnapshots(void);
static id gaAppend(id a, id b) {
    if (!a) return b ? b : nsstr("");
    return M1(a, "stringByAppendingString:", b ? b : nsstr(""));
}
static id gaLL(long long n) {
    id c = CLS("NSNumber");
    if (c && responds(c, "numberWithLongLong:"))
        return M(((id (*)(id, SEL, long long))objc_msgSend)(
            c, S("numberWithLongLong:"), n), "description");
    return nsstr("0");
}
static id gaFM(void) { return M(CLS("NSFileManager"), "defaultManager"); }
static BOOL gaMakeDir(id path) {
    id fm = gaFM();
    return fm && path &&
        responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:") &&
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(fm,
            S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            path, YES, NULL, NULL);
}
static BOOL gaMove(id from, id to) {
    id fm = gaFM();
    return fm && from && to && responds(fm, "moveItemAtPath:toPath:error:") &&
        ((BOOL (*)(id, SEL, id, id, id *))objc_msgSend)(fm,
            S("moveItemAtPath:toPath:error:"), from, to, NULL);
}
static BOOL gaCopy(id from, id to) {
    id fm = gaFM();
    return fm && from && to && responds(fm, "copyItemAtPath:toPath:error:") &&
        ((BOOL (*)(id, SEL, id, id, id *))objc_msgSend)(fm,
            S("copyItemAtPath:toPath:error:"), from, to, NULL);
}
static void gaRemove(id path) {
    id fm = gaFM();
    if (fm && path && responds(fm, "removeItemAtPath:error:"))
        ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("removeItemAtPath:error:"), path, NULL);
}
static id gaJoin(id a, const char *b) {
    return (a && b) ? M1(a, "stringByAppendingPathComponent:", nsstr(b)) : NULL;
}
static id gaDictGet(id d, const char *k) {
    return (d && k && responds(d, "objectForKey:"))
        ? M1(d, "objectForKey:", nsstr(k)) : NULL;
}
static id gaStr(id o) { return isKind(o, "NSString") ? o : NULL; }
static NSUInteger gaLen(id s) {
    return (s && responds(s, "length"))
        ? ((NSUInteger (*)(id, SEL))objc_msgSend)(s, S("length")) : 0;
}
static const char *gaUTF8(id s) {
    return (s && responds(s, "UTF8String"))
        ? ((const char *(*)(id, SEL))objc_msgSend)(s, S("UTF8String")) : NULL;
}
static id gaPlist(id path) {
    id c = CLS("NSDictionary");
    id d = (c && path && fileExists(path) &&
            responds(c, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(c,
            S("dictionaryWithContentsOfFile:"), path) : NULL;
    return isKind(d, "NSDictionary") ? d : NULL;
}
static BOOL gaClsHasInst(id cls, const char *sel) {
    return cls && sel &&
        class_getInstanceMethod((Class)cls, S(sel)) != NULL;
}
static void gaSetGlobal(id *slot, id value) {
    if (*slot) MV(*slot, "release");
    *slot = value ? retain(value) : NULL;
}
// Bottom toast over the grid; seconds<=0 keeps it until replaced.
static void gaShowToast(id text, double seconds) {
    if (guestForegroundActive()) return; // never paint over a guest
    id view = hostView();
    if (!view) view = topView();
    if (!view || !text) return;
    CGRect b = MRect(view, "bounds");
    if (b.size.width <= 0) return;
    CGFloat w = b.size.width - 32;
    if (w > 520) w = 520;
    CGFloat h = gaLen(text) > 42 ? 76 : 52;
    CGRect f = rectMake((b.size.width - w) / 2,
                        b.size.height - 96 - h, w, h);
    if (!gGridAddToast) {
        gGridAddToast = M(CLS("UIView"), "alloc");
        if (!gGridAddToast) return;
        gGridAddToast = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gGridAddToast, S("initWithFrame:"), f));
        if (!gGridAddToast) return;
        id bg = M(CLS("UIColor"), "blackColor");
        if (bg && responds(bg, "colorWithAlphaComponent:"))
            bg = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                bg, S("colorWithAlphaComponent:"), 0.82);
        MV1(gGridAddToast, "setBackgroundColor:", bg);
        MVD(M(gGridAddToast, "layer"), "setCornerRadius:", 16);
        MVB(gGridAddToast, "setClipsToBounds:", YES);
        MVB(gGridAddToast, "setUserInteractionEnabled:", NO);
        gGridAddToastLabel = M(CLS("UILabel"), "alloc");
        if (gGridAddToastLabel) {
            gGridAddToastLabel = retain(
                ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    gGridAddToastLabel, S("initWithFrame:"),
                    rectMake(14, 4, w - 28, h - 8)));
            MV1(gGridAddToastLabel, "setTextColor:",
                M(CLS("UIColor"), "whiteColor"));
            MVL(gGridAddToastLabel, "setTextAlignment:", 1);
            MVL(gGridAddToastLabel, "setNumberOfLines:", 3);
            id fontCls = CLS("UIFont");
            if (fontCls && responds(fontCls, "systemFontOfSize:"))
                MV1(gGridAddToastLabel, "setFont:",
                    ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("systemFontOfSize:"), 15));
            MV1(gGridAddToast, "addSubview:", gGridAddToastLabel);
        }
    }
    MVRect(gGridAddToast, "setFrame:", f);
    if (gGridAddToastLabel) {
        MVRect(gGridAddToastLabel, "setFrame:",
               rectMake(14, 4, w - 28, h - 8));
        MV1(gGridAddToastLabel, "setText:", text);
    }
    BOOL toastWasHidden = MB(gGridAddToast, "isHidden") ||
        M(gGridAddToast, "superview") != view ||
        gGridAddToastFadingGen == gGridAddToastGen;
    {
        // Always clear a leftover fade-out: cancelTransientState
        // bumps the generation without removing the forwards-fill
        // opacity-0 animation, which would keep this new toast
        // invisible in presentation despite model alpha 1.
        id layer = M(gGridAddToast, "layer");
        if (layer && responds(layer, "removeAnimationForKey:")) {
            MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastOut"));
            MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastIn"));
        }
        gGridAddToastFadingGen = 0;
    }
    if (M(gGridAddToast, "superview") != view) {
        MV(gGridAddToast, "removeFromSuperview");
        MV1(view, "addSubview:", gGridAddToast);
    }
    resetViewVisual(gGridAddToast);
    MVB(gGridAddToast, "setHidden:", NO);
    bringFrontIfNeeded(view, gGridAddToast);
    if (toastWasHidden) {
        id layer = M(gGridAddToast, "layer");
        id animCls = CLS("CABasicAnimation");
        id anim = (animCls && responds(animCls, "animationWithKeyPath:"))
            ? M1(animCls, "animationWithKeyPath:", nsstr("opacity")) : NULL;
        if (layer && anim) {
            id numCls = CLS("NSNumber");
            if (numCls && responds(numCls, "numberWithDouble:")) {
                MV1(anim, "setFromValue:", ((id (*)(id, SEL, double))objc_msgSend)(
                    numCls, S("numberWithDouble:"), 0.0));
                MV1(anim, "setToValue:", ((id (*)(id, SEL, double))objc_msgSend)(
                    numCls, S("numberWithDouble:"), 1.0));
            }
            MVD(anim, "setDuration:", 0.18);
            setNativeFrameRate(anim);
            setNativeTiming(anim, "easeOut");
            if (responds(layer, "addAnimation:forKey:"))
                ((void (*)(id, SEL, id, id))objc_msgSend)(layer,
                    S("addAnimation:forKey:"), anim, nsstr("lcsgToastIn"));
        }
    }
    NSInteger gen = ++gGridAddToastGen;
    if (seconds > 0 && gHelper &&
        responds(gHelper, "performSelector:withObject:afterDelay:")) {
        id numCls = CLS("NSNumber");
        id genNum = (numCls && responds(numCls, "numberWithInteger:"))
            ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), gen) : NULL;
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("gridAddToastHide:"), genNum, seconds);
    }
}
static void helperGridAddToastHide(id self, SEL cmd, id genNum) {
    (void)self; (void)cmd;
    NSInteger gen = (genNum && responds(genNum, "integerValue"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(genNum, S("integerValue")) : 0;
    if (!gGridAddToast) return;
    if (gen < 0) { // fade-out finished: hide for real
        if (-gen == gGridAddToastGen) {
            MVB(gGridAddToast, "setHidden:", YES);
            id layer = M(gGridAddToast, "layer");
            if (layer && responds(layer, "removeAnimationForKey:"))
                MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastOut"));
            if (gGridAddToastFadingGen == -gen) gGridAddToastFadingGen = 0;
        }
        return;
    }
    if (gen != gGridAddToastGen || MB(gGridAddToast, "isHidden")) return;
    // Symmetric with the 0.18s easeOut fade-in: fade out instead
    // of vanishing in one frame. Presentation-only CA animation;
    // the model alpha stays 1 so a re-show mid-fade just removes
    // the animation and fades back in (generation-guarded).
    id layer = M(gGridAddToast, "layer");
    id animCls = CLS("CABasicAnimation");
    id anim = (animCls && responds(animCls, "animationWithKeyPath:"))
        ? M1(animCls, "animationWithKeyPath:", nsstr("opacity")) : NULL;
    if (!layer || !anim || !gHelper ||
        !responds(gHelper, "performSelector:withObject:afterDelay:")) {
        MVB(gGridAddToast, "setHidden:", YES);
        return;
    }
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithDouble:")) {
        MV1(anim, "setFromValue:", ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 1.0));
        MV1(anim, "setToValue:", ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 0.0));
    }
    MVD(anim, "setDuration:", 0.18);
    setNativeFrameRate(anim);
    setNativeTiming(anim, "easeIn");
    MVB(anim, "setRemovedOnCompletion:", NO);
    MV1(anim, "setFillMode:", nsstr("forwards"));
    if (responds(layer, "addAnimation:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(layer,
            S("addAnimation:forKey:"), anim, nsstr("lcsgToastOut"));
    gGridAddToastFadingGen = gen;
    id negNum = (numCls && responds(numCls, "numberWithInteger:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), -gen) : NULL;
    ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
        gHelper, S("performSelector:withObject:afterDelay:"),
        S("gridAddToastHide:"), negNum, 0.18);
}
static void gaCleanupWork(void) {
    if (gGAWorkDir) gaRemove(gGAWorkDir);
}
static void gaFailMain(void *ctx) {
    id reason = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    cancelDelayed("gridAddPoll:"); // no stale chain for the next add
    gGridAddBusy = NO;
    gaClearSnapshots();
    gaCleanupWork();
    gaShowToast(reason ? reason : nsstr("安装失败"), 6.0);
    if (reason) MV(reason, "release");
    if (pool) MV(pool, "release");
}
static void gaFailAsync(id reason) {
    dispatch_async_f(&_dispatch_main_q,
                     retain(reason ? reason : nsstr("安装失败")),
                     gaFailMain);
}
static void gaSucceedMain(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    cancelDelayed("gridAddPoll:");
    if (gGABackup) gaRemove(gGABackup);
    gaClearSnapshots();
    gaCleanupWork();
    gGridAddBusy = NO;
    id name = gGAName ? gGAName : nsstr("");
    gaShowToast(gaAppend(nsstr("安装完成："), name), 3.5);
    // Grid never hid; just rescan so the new app appears in place.
    rescanApps();
    refresh();
    cancelDelayed("addFlowRescan:");
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("addFlowRescan:"), NULL, 2.0);
    if (pool) MV(pool, "release");
}
static void gaRollback(void) {
    if (gGATarget && fileExists(gGATarget)) gaRemove(gGATarget);
    if (gGABackup && gGATarget && fileExists(gGABackup))
        gaMove(gGABackup, gGATarget);
}
static BOOL gaIdMatches(id cand, id bundle, BOOL *exactOut) {
    if (exactOut) *exactOut = NO;
    const char *a = gaUTF8(cand), *b = gaUTF8(bundle);
    if (!a || !b || !a[0] || !b[0]) return NO;
    long i = 0;
    while (a[i] && b[i]) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return NO;
        i++;
    }
    if (!a[i] && !b[i]) { if (exactOut) *exactOut = YES; return YES; }
    return a[i] == '.' || b[i] == '.';
}
static id gaFindExisting(id bundle, id *oldInfoOut, id *versionOut) {
    if (oldInfoOut) *oldInfoOut = NULL;
    if (versionOut) *versionOut = NULL;
    id dir = appsDirPath();
    id entries = dirEntries(dir);
    id best = NULL, bestInfo = NULL, bestVer = NULL;
    int bestScore = 0;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (!hasSuffix(e, ".app")) continue;
        id appPath = M1(dir, "stringByAppendingPathComponent:", e);
        id info = gaPlist(gaJoin(appPath, "Info.plist"));
        id lc = gaPlist(gaJoin(appPath, "LCAppInfo.plist"));
        if (!info && !lc) continue;
        int score = 0; BOOL exact = NO;
        id ids[5] = {gaDictGet(lc, "LCOrignalBundleIdentifier"),
                     gaDictGet(lc, "LCOriginalBundleIdentifier"),
                     gaDictGet(lc, "LCBundleIdentifier"),
                     gaDictGet(info, "CFBundleIdentifier"),
                     gaDictGet(lc, "CFBundleIdentifier")};
        for (int k = 0; k < 5; k++)
            if (gaIdMatches(gaStr(ids[k]), bundle, &exact))
                score = exact ? 100 : (score < 60 ? 60 : score);
        if (score > bestScore) {
            bestScore = score; best = appPath; bestInfo = lc;
            bestVer = gaStr(gaDictGet(info, "CFBundleShortVersionString"));
            if (!bestVer) bestVer = gaStr(gaDictGet(info, "CFBundleVersion"));
        }
    }
    if (oldInfoOut) *oldInfoOut = bestInfo;
    if (versionOut) *versionOut = bestVer;
    return bestScore > 0 ? best : NULL;
}
static id gaAppsSnapshot(void) {
    id dir = appsDirPath();
    id entries = dirEntries(dir);
    if (!dir || !entries) return NULL;
    id snap = M(CLS("NSMutableDictionary"), "dictionary");
    if (!snap || !responds(snap, "setObject:forKey:")) return NULL;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (!hasSuffix(e, ".app")) continue;
        id appPath = M1(dir, "stringByAppendingPathComponent:", e);
        // Dir stamp moves when files land/leave inside; the two
        // plist stamps move on extract/replace and on the host
        // writing its LCAppInfo.plist, so a same-version reinstall
        // still differs from the baseline.
        id stamp = gaAppend(fileStamp(appPath), nsstr("|"));
        stamp = gaAppend(stamp, fileStamp(gaJoin(appPath, "Info.plist")));
        stamp = gaAppend(stamp, nsstr("|"));
        stamp = gaAppend(stamp, fileStamp(gaJoin(appPath, "LCAppInfo.plist")));
        ((void (*)(id, SEL, id, id))objc_msgSend)(snap,
            S("setObject:forKey:"), stamp ? stamp : nsstr("-"), e);
    }
    return snap;
}
static BOOL gaSnapshotDiffers(id a, id b) {
    if (!a || !b) return NO;
    if (MCount(a) != MCount(b)) return YES;
    id keys = M(a, "allKeys");
    for (NSUInteger i = 0; i < MCount(keys); i++) {
        id k = MAt(keys, i);
        id va = gaStr(gaDictGet(a, gaUTF8(k)));
        id vb = gaStr(gaDictGet(b, gaUTF8(k)));
        if (!va || !vb || !strEq(va, gaUTF8(vb))) return YES;
    }
    return NO;
}
static void gaClearSnapshots(void) {
    gaSetGlobal(&gGAInitialApps, NULL);
    gaSetGlobal(&gGALastApps, NULL);
}
static void gaFallbackMain(void *ctx);
static void helperGridAddPoll(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gGridAddBusy) return;
    if (gGAStage == 1) { // signing: only the timeout matters
        if (nowSeconds() - gGAStart > 900) {
            cancelDelayed("gridAddPoll:");
            gaRollback();
            gGridAddBusy = NO;
            gaCleanupWork();
            gaShowToast(nsstr("安装超时：宿主签名未回调，已回滚。"), 6.0);
        } else if (gHelper &&
                   responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("gridAddPoll:"), NULL, 5.0);
        return;
    }
    BOOL done = NO;
    id snap = gaAppsSnapshot();
    if (snap && gGAInitialApps) {
        if (gaSnapshotDiffers(gGAInitialApps, snap) &&
            MCount(snap) >= MCount(gGAInitialApps)) {
            // Changed vs the pre-install baseline (a pure removal
            // is the replace-in-progress gap, not completion).
            // Require the same changed state on two consecutive
            // polls (2s apart) so a half-extracted .app whose
            // stamps are still moving does not count as finished.
            if (gGALastApps && !gaSnapshotDiffers(gGALastApps, snap))
                done = YES;
            else
                gaSetGlobal(&gGALastApps, snap);
        } else {
            gaSetGlobal(&gGALastApps, NULL);
        }
    } else {
        // Snapshot unavailable: legacy count/bundle checks.
        id ver = NULL;
        id found = gGABundle ? gaFindExisting(gGABundle, NULL, &ver) : NULL;
        if (found && gGAVersion && ver && strEq(ver, gaUTF8(gGAVersion)))
            done = YES;
        else if (found && ver && gGAInitialVersion &&
                 !strEq(ver, gaUTF8(gGAInitialVersion)))
            done = YES;
        else if (MCount(gFolders) != gGAInitialCount && appsCountChanged())
            done = YES;
        else if (!gGABundle && appsCountChanged())
            done = YES;
    }
    if (done) { gaSucceedMain(NULL); return; }
    if (++gGAPollCount > 150) { // ~300s
        cancelDelayed("gridAddPoll:");
        gGridAddBusy = NO;
        gaClearSnapshots();
        gaCleanupWork();
        gaShowToast(nsstr("安装未确认完成，请稍后刷新查看。"), 6.0);
        return;
    }
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("gridAddPoll:"), NULL, 2.0);
}
// Fallback: upstream InstallAppNotification install entry.
static void gaFallbackMain(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id fileURL = gGAIPA ? M1(CLS("NSURL"), "fileURLWithPath:", gGAIPA) : NULL;
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (!center || !fileURL ||
        !responds(center, "postNotificationName:object:")) {
        gGridAddBusy = NO;
        gaCleanupWork();
        gaShowToast(nsstr("安装失败：找不到宿主安装接口。"), 6.0);
        if (pool) MV(pool, "release");
        return;
    }
    id obj = M(CLS("NSMutableDictionary"), "dictionary");
    if (obj) {
        ((void (*)(id, SEL, id, id))objc_msgSend)(obj,
            S("setObject:forKey:"), fileURL, nsstr("url"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(obj,
            S("setObject:forKey:"), fileURL, nsstr("fileURL"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(obj,
            S("setObject:forKey:"), gGAIPA, nsstr("path"));
        if (gGABundle)
            ((void (*)(id, SEL, id, id))objc_msgSend)(obj,
                S("setObject:forKey:"), gGABundle, nsstr("bundleID"));
    }
    gGAStage = 2;
    gGAPollCount = 0;
    // Private baseline BEFORE the host installer runs; rescans
    // during/after install cannot rewrite it (see gGAInitialApps).
    gaSetGlobal(&gGAInitialApps, gaAppsSnapshot());
    gaSetGlobal(&gGALastApps, NULL);
    gGAInitialCount = MCount(gFolders);
    id initVer = NULL;
    if (gGABundle) gaFindExisting(gGABundle, NULL, &initVer);
    gaSetGlobal(&gGAInitialVersion, initVer);
    ((void (*)(id, SEL, id, id))objc_msgSend)(center,
        S("postNotificationName:object:"),
        nsstr("InstallAppNotification"), obj);
    gaShowToast(gaAppend(nsstr("正在后台安装："),
                         gGAName ? gGAName : nsstr("")), 0);
    cancelDelayed("gridAddPoll:"); // exactly one poll chain
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("gridAddPoll:"), NULL, 2.0);
    if (pool) MV(pool, "release");
}
static void gaCopyAndInstall(void *ctx) {
    id url = (id)ctx; // retained picked file URL
    id pool = M(CLS("NSAutoreleasePool"), "new");
    BOOL scoped = url && responds(url, "startAccessingSecurityScopedResource")
        ? ((BOOL (*)(id, SEL))objc_msgSend)(
            url, S("startAccessingSecurityScopedResource")) : NO;
    id srcPath = url ? gaStr(M(url, "path")) : NULL;
    id fm = gaFM();
    id tmpURL = fm ? M(fm, "temporaryDirectory") : NULL;
    id tmp = tmpURL ? gaStr(M(tmpURL, "path")) : NULL;
    if (!tmp) tmp = documentsPath();
    id work = gaAppend(gaAppend(nsstr("LCSimpleGridAdd-"),
                                gaLL((long long)nowSeconds())),
                       nsstr("-"));
    work = tmp ? M1(tmp, "stringByAppendingPathComponent:", work) : NULL;
    gaSetGlobal(&gGAWorkDir, work);
    gaSetGlobal(&gGAIPA, gaJoin(work, "App.ipa"));
    gaSetGlobal(&gGATarget, NULL);
    gaSetGlobal(&gGABackup, NULL);
    gaSetGlobal(&gGABundle, NULL);
    gaSetGlobal(&gGAVersion, NULL);
    id fileName = url ? gaStr(M(url, "lastPathComponent")) : NULL;
    if (fileName && responds(fileName, "stringByDeletingPathExtension"))
        fileName = M(fileName, "stringByDeletingPathExtension");
    gaSetGlobal(&gGAName, fileName ? fileName : nsstr(""));
    BOOL ok = work && gaMakeDir(work) && srcPath && gGAIPA &&
              gaCopy(srcPath, gGAIPA);
    if (scoped && responds(url, "stopAccessingSecurityScopedResource"))
        MV(url, "stopAccessingSecurityScopedResource");
    if (url) MV(url, "release");
    if (!ok) {
        gaFailAsync(nsstr("安装失败：无法读取所选 IPA 文件。"));
        if (pool) MV(pool, "release");
        return;
    }
    // Host installer appends the in-memory model; self
    // extract/sign left the app unlaunchable until restart
    // (pure-Swift host model is not ObjC-visible to sync).
    dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
    if (pool) MV(pool, "release");
}
static void helperDocPickerDone(id self, SEL cmd, id picker, id urls) {
    (void)self; (void)cmd;
    id url = MCount(urls) ? MAt(urls, 0) : NULL;
    if (picker && responds(picker, "dismissViewControllerAnimated:completion:"))
        ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
            picker, S("dismissViewControllerAnimated:completion:"), YES, NULL);
    refresh(); // grid was never hidden; just re-assert it
    if (!url) return;
    if (gGridAddBusy) {
        gaShowToast(nsstr("正在安装，请稍候…"), 3.0);
        return;
    }
    gGridAddBusy = YES;
    gaShowToast(nsstr("正在后台安装…"), 0);
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, retain(url), gaCopyAndInstall);
    else gaCopyAndInstall(retain(url));
}
static void helperDocPickerCancel(id self, SEL cmd, id picker) {
    (void)self; (void)cmd;
    if (picker && responds(picker, "dismissViewControllerAnimated:completion:"))
        ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
            picker, S("dismissViewControllerAnimated:completion:"), YES, NULL);
    refresh(); // back on the grid, nothing changed
}
static void presentGridAddPicker(void) {
    if (guestForegroundActive()) return;
    if (gGridAddBusy) {
        gaShowToast(nsstr("正在安装，请稍候…"), 3.0);
        return;
    }
    id vc = topVC();
    id pickerCls = CLS("UIDocumentPickerViewController");
    if (!vc || !pickerCls) {
        gaShowToast(nsstr("无法打开文件选择器"), 3.5);
        return;
    }
    id picker = NULL;
    id types = M(CLS("NSMutableArray"), "array");
    id utCls = CLS("UTType");
    if (types && utCls && responds(utCls, "typeWithFilenameExtension:")) {
        id ipaType = ((id (*)(id, SEL, id))objc_msgSend)(
            utCls, S("typeWithFilenameExtension:"), nsstr("ipa"));
        if (ipaType) MV1(types, "addObject:", ipaType);
        if (responds(utCls, "typeWithIdentifier:")) {
            id utiType = ((id (*)(id, SEL, id))objc_msgSend)(
                utCls, S("typeWithIdentifier:"),
                nsstr("com.apple.itunes.ipa"));
            if (utiType) MV1(types, "addObject:", utiType);
        }
    }
    if (types && MCount(types) &&
        gaClsHasInst(pickerCls, "initForOpeningContentTypes:")) {
        picker = ((id (*)(id, SEL, id))objc_msgSend)(
            M(pickerCls, "alloc"), S("initForOpeningContentTypes:"), types);
    }
    if (!picker &&
        gaClsHasInst(pickerCls, "initWithDocumentTypes:inMode:")) {
        id docTypes = M(CLS("NSMutableArray"), "array");
        if (docTypes) MV1(docTypes, "addObject:", nsstr("public.data"));
        picker = ((id (*)(id, SEL, id, NSInteger))objc_msgSend)(
            M(pickerCls, "alloc"), S("initWithDocumentTypes:inMode:"),
            docTypes, 0); // import mode: copies into sandbox
    }
    if (!picker) {
        gaShowToast(nsstr("无法打开文件选择器"), 3.5);
        return;
    }
    MV1(picker, "setDelegate:", gHelper);
    if (responds(picker, "setAllowsMultipleSelection:"))
        MVB(picker, "setAllowsMultipleSelection:", NO);
    // Presented over the grid; grid is NOT hidden and the
    // original page is never exposed.
    if (responds(vc, "presentViewController:animated:completion:"))
        ((void (*)(id, SEL, id, BOOL, id))objc_msgSend)(
            vc, S("presentViewController:animated:completion:"),
            picker, YES, NULL);
    MV(picker, "release");
}

static void helperAddTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    loadEditModeOnce();
    presentGridAddPicker();
}
static void helperNavSwitchRetry(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    if (!arg || !responds(arg, "integerValue")) return;
    NSInteger kind = ((NSInteger (*)(id, SEL))objc_msgSend)(arg, S("integerValue"));
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (!tbc) return;
    NSInteger idx = tabIndexFor((int)kind);
    NSInteger cur = responds(tbc, "selectedIndex")
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(tbc, S("selectedIndex")) : -1;
    if (idx >= 0 && cur != idx) {
        applyHostTabIndex(tbc, idx);
        refresh();
    }
}
static void helperNavSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gNavMode = sender ? MB(sender, "isOn") : !gNavMode;
    savePrefs();
    if (gNavMode) switchHostTab(1); // simple: land on App page
    gGridBuilt = NO; // bottom reserve differs, rebuild geometry
    refresh();
    applyNavLayout();
    showSettingsPanel();
}
// Floating-ball long-press settings switch: persisted here and
// broadcast to the gesture plugin, which owns the orb panel.
// Off = long-pressing the ball does not open its settings
// (single/double tap unchanged).
static void helperOrbLongSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gOrbLongSettings = sender ? MB(sender, "isOn") : !gOrbLongSettings;
    gEditLoaded = YES;
    savePrefs();
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    id dict = M(CLS("NSMutableDictionary"), "dictionary");
    id numCls = CLS("NSNumber");
    id num = (numCls && responds(numCls, "numberWithBool:"))
        ? ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gOrbLongSettings)
        : NULL;
    if (dict && num)
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), num, nsstr("on"));
    if (center && responds(center, "postNotificationName:object:userInfo:"))
        ((void (*)(id, SEL, id, id, id))objc_msgSend)(
            center, S("postNotificationName:object:userInfo:"),
            nsstr("LCOrbLongPressSettingsNotification"), NULL, dict);
}

static void helperInstall(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    refresh(); // button only; grid stays hidden until tapped
}
// v11.9: app/scene lifecycle -> re-judge and restore after guest exit
// v11.9 gesture delegate: coexist with host/other plugins, never
// require failure of system edge gestures, and receive no touches
// while a guest is running or when edit+drag are both off.
static BOOL helperShouldSimultaneous(id self, SEL cmd, id g1, id g2) {
    (void)self; (void)cmd; (void)g1; (void)g2; return YES;
}
static BOOL helperShouldRequireFailure(id self, SEL cmd, id g1, id g2) {
    (void)self; (void)cmd; (void)g1; (void)g2; return NO;
}
static BOOL helperShouldReceiveTouch(id self, SEL cmd, id g, id touch) {
    (void)self; (void)cmd; (void)g; (void)touch;
    return YES; // v11.10: never reject touches
}
// Physical rotation is the one trigger that always fires when
// the user uprights the phone after a landscape-video return.
// The host scene may already be portrait (or stuck landscape),
// so no viewWillTransition/layout/appear fires then and the
// landscape-built grid never rebuilt. Re-judge size here;
// refresh keeps its guest-foreground gate, and the assert chain
// retries while signals settle.
static void helperDeviceOrientation(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    if (!gEnabled || gPrivacyAuthBusy) return;
    // Face-up/face-down/unknown are not rotations: arming the
    // page guard + refresh + size assert for them only churns
    // and can suppress a legitimate entry-to-home.
    id dev = M(CLS("UIDevice"), "currentDevice");
    NSInteger devOrient = (dev && responds(dev, "orientation"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(dev, S("orientation")) : 0;
    if (devOrient < 1 || devOrient > 4) return;
    armRotationGuard(); // hold sub/privacy page across relayout
    scheduleRefresh();
    scheduleRotationAssert();
}
static void helperLifecycle(id self, SEL cmd, id note) {
    (void)self; (void)cmd;
    id name = note ? M(note, "name") : NULL;
    const char *n = name ? ((const char *(*)(id, SEL))objc_msgSend)(
        name, S("UTF8String")) : NULL;
    BOOL active = n && (strstr(n, "DidBecomeActive") ||
                        strstr(n, "SceneDidActivate"));
    // The Face ID prompt itself resigns/becomes active. Running
    // the normal cancel/refresh here ate the pending privacy
    // action before the LA reply arrived, so a passed Face ID
    // changed nothing. The auth reply applies the mode and
    // restores the settings panel itself.
    if (gPrivacyAuthBusy) return;
    // UIApplication + UIScene lifecycle notifications both fire for
    // one foreground/background transition, so this handler ran
    // twice back to back (double cancel / double refresh+rescan).
    // Skip a same-state repeat within 0.5s; a real transition
    // always flips the state first. The active side also queues a
    // coalesced trailing refresh so the final state is re-asserted
    // even if the first pass ran before the host settled.
    static NSInteger lastState = -1; // 1 active, 0 inactive
    static double lastAt = 0;
    double now = nowSeconds();
    if (now > 0 && lastAt > 0 && now - lastAt < 0.5 &&
        lastState == (active ? 1 : 0)) {
        if (active) scheduleRefresh();
        return;
    }
    lastState = active ? 1 : 0;
    lastAt = now;
    if (!active) {
        // Resign/background/multitask swipe: close only our own
        // transient UI (dim panels, drag, jiggle) so
        // none of it greets the user as a grey layer on return.
        // No host writes, no refresh: guest launch stays untouched.
        cancelTransientState(YES);
        return;
    }
    // v11.12: becoming active may mean the GUEST came forward, not
    // the host. Only restore when clearly back on the App page
    // with no guest window foreground; no delayed install spam.
    if (gAddFlowHidden) scheduleAddFlowCheck();
    applyNavLayout(); // simple/native tab-bar state, guest included
    NSInteger lifeState = pageState();
    BOOL lifeGuest = (lifeState == 0 || lifeState == 1)
        ? guestForegroundActive() : NO; // full window scan, once
    if (lifeState == 1 && !lifeGuest) {
        rescanAppsOnEntry(); // update may have finished meanwhile
        refresh();
    } else if (lifeState == 0 && !lifeGuest) {
        refresh(); // other host page: restore stale chain, hide grid
    } else if (lifeState == -1) {
        // Unknown at cold start / scene settle: pageState may
        // resolve a beat later with no further trigger. The
        // bounded gear assert re-judges and refreshes only with
        // App-page evidence; it never touches a guest/other tab.
        scheduleChromeAssert();
    }
    if (overlaySizeStale()) scheduleRotationAssert();
}
// Floating-ball single tap posts this: back to the home screen
// (first normal screen), vertical scroll reset.
static void helperAppInstalled(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Source-page install finished: rescan now (card + host sync)
    // and once more shortly after, in case signing was still
    // writing when the first scan ran.
    rescanApps();
    cancelDelayed("addFlowRescan:");
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("addFlowRescan:"), NULL, 2.0);
}
static BOOL overlayOnScreen(void) {
    return gOverlay && M(gOverlay, "superview") &&
           !MB(gOverlay, "isHidden") && M(gOverlay, "window");
}
static void helperGoHomePageAssert(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    if (!gEnabled || !overlayOnScreen()) return;
    // The animated jump can be interrupted by showHome's async
    // presentation refresh / a trailing refresh snapping the
    // offset back to the sub/privacy screen. Re-assert the home
    // landing once, shortly after the tap.
    gCurrentPage = homeDisplayPage();
    gEntryResetScroll = YES;
    CGFloat w = MRect(gOverlay, "bounds").size.width;
    if (w > 0 && responds(gOverlay, "setContentOffset:animated:")) {
        CGPoint off; off.x = gCurrentPage * w; off.y = 0;
        ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
            gOverlay, S("setContentOffset:animated:"), off, YES);
    }
    for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++) {
        id pv = MAt(gPageViews, pi);
        if (pv && responds(pv, "setContentOffset:")) {
            CGPoint topOff; topOff.x = 0; topOff.y = 0;
            ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                pv, S("setContentOffset:"), topOff);
        }
    }
    gEntryResetScroll = NO;
    updatePageIndicator();
}
static void helperGoHomePage(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    if (!gEnabled) return;
    // Only jump when the App grid is actually on screen (sub /
    // privacy screen orb single-tap). The overlay being attached,
    // visible and in a window is the direct evidence; do NOT also
    // require pageState()/guestForegroundActive() to agree: a
    // background-kept-alive guest window made guestForeground
    // read YES on the App page and silently ate the tap, and in
    // simple mode the hidden tab bar can make pageState unknown.
    // The ball already called showHome before posting, so a guest
    // is no longer foreground here. Only when the overlay is not
    // on screen do the old gates decide (source/module/settings
    // or guest foreground: driving the hidden grid from there
    // caused bottom-bar / grey-page bugs before).
    if (!overlayOnScreen() &&
        (pageState() != 1 || guestForegroundActive())) return;
    // Explicit orb go-home wins over the rotation page-keep
    // guard; otherwise a refresh inside the guard window would
    // restore the held sub/privacy page and undo the tap.
    gRotationGuardUntil = 0;
    gRotationKeepPage = -1;
    // Orb return from a landscape guest: arm the size assert so
    // uprighting the phone afterwards re-asserts portrait size
    // even if no further layout/appear hook fires.
    scheduleRotationAssert();
    cancelTransientState(YES); // dim panel/jiggle must not cover grid
    gEntryResetScroll = YES;
    gCurrentPage = homeDisplayPage();
    if (gOverlay && responds(gOverlay, "setContentOffset:animated:")) {
        CGFloat w = MRect(gOverlay, "bounds").size.width;
        if (w > 0) {
            CGPoint off; off.x = gCurrentPage * w; off.y = 0;
            ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
                gOverlay, S("setContentOffset:animated:"), off, YES);
        }
    }
    // No refresh() here: its entry block snapped the offset
    // non-animated and a rebuild could reset it back. The delayed
    // assert re-lands home if anything overwrote the jump.
    updatePageIndicator();
    cancelDelayed("goHomePageAssert:");
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("goHomePageAssert:"), NULL, 0.45);
}
static void helperScrollDidScroll(id self, SEL cmd, id scrollView) {
    (void)self; (void)cmd;
    // Dragging a page (or its deceleration) cancels any icon tap
    // in flight: release after a page drag must not open the app.
    if (scrollView && (MB(scrollView, "isDragging") ||
                       MB(scrollView, "isDecelerating")))
        gPageDragAt = nowSeconds();
    if (scrollView != gOverlay) return;
    CGRect b = MRect(scrollView, "bounds");
    if (b.size.width <= 0) return;
    // Rotation snap is not a page change: when the width no
    // longer matches the built width, the paging scroll view
    // snaps the old offset to the nearest page at the new width
    // (sub-screen 2x390 -> 1x844 = home) and fires this delegate
    // with no finger down. Adopting that page is what jumped a
    // sub-screen home in landscape. Hold the current page until
    // the rebuild re-snaps the offset to it. A real user drag
    // disarms the guard and pages normally.
    BOOL userDrag = MB(scrollView, "isDragging");
    // A manual page drag wins over the orb single-tap go-home
    // assert: do not yank the user home 0.45s after they paged.
    // Cancel once per drag: this delegate fires every frame and
    // cancelPreviousPerformRequests scans the runloop's delayed
    // performs each call -- main-thread work inside the swipe.
    static BOOL goHomeCancelDone = NO;
    if (userDrag && !goHomeCancelDone) {
        goHomeCancelDone = YES;
        cancelDelayed("goHomePageAssert:");
    } else if (!userDrag) goHomeCancelDone = NO;
    if (userDrag) {
        gRotationGuardUntil = 0;
        gRotationKeepPage = -1;
        gEntryResetScroll = NO; // user paging wins over entry landing
    } else if ((gGridBuilt && b.size.width != gBuiltWidth) ||
               rotationGuardActive()) {
        if (!rotationGuardActive()) armRotationGuard();
        return;
    }
    NSInteger page = (NSInteger)((b.origin.x / b.size.width) + 0.5);
    if (page < 0) page = 0;
    if (page > effectivePageCount() - 1) page = effectivePageCount() - 1;
    if (page != gCurrentPage) {
        gCurrentPage = page;
        updatePageVisibility();
        updatePageIndicator();
    }
}

// Paging settle net. Native pagingEnabled snaps on release,
// but an interrupted deceleration (gesture cancelled by a
// long-press/panel, a refresh touching the offset) can rest
// between screens with cards cut on both sides. When scrolling
// truly ends off-boundary, animate to the nearest page --
// exactly what native paging would have done. On-boundary
// (the normal case) this is a no-op.
static void snapPagingToNearestPage(id scrollView) {
    if (!scrollView || scrollView != gOverlay || gDragging) return;
    CGRect b = MRect(scrollView, "bounds");
    if (b.size.width <= 0 || !gGridBuilt ||
        gBuiltWidth != b.size.width) return;
    CGFloat ratio = b.origin.x / b.size.width;
    NSInteger pg = (NSInteger)(ratio + 0.5);
    NSInteger effPages = effectivePageCount();
    if (pg < 0) pg = 0;
    if (pg > effPages - 1) pg = effPages - 1;
    CGFloat target = pg * b.size.width;
    CGFloat drift = b.origin.x - target;
    if (drift < 0) drift = -drift;
    gCurrentPage = pg;
    updatePageVisibility();
    updatePageIndicator();
    if (drift <= 1.0) return;
    if (responds(scrollView, "setContentOffset:animated:")) {
        CGPoint off; off.x = target; off.y = 0;
        ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
            scrollView, S("setContentOffset:animated:"), off, YES);
    }
}
static void helperScrollDidEndDecelerating(id self, SEL cmd, id scrollView) {
    (void)self; (void)cmd;
    snapPagingToNearestPage(scrollView);
}
static void helperScrollDidEndDragging(id self, SEL cmd, id scrollView,
                                       BOOL willDecelerate) {
    (void)self; (void)cmd;
    if (!willDecelerate) snapPagingToNearestPage(scrollView);
}
static void applyWiggleToCards(void) {
    if (!gCardViews) return;
    // Same cache key as the duration sync: re-adding the wiggle
    // animation on every refresh also restarted its phase.
    static NSInteger syncedGen = -1;
    static BOOL syncedJiggle = NO;
    if (syncedGen == gBuildGen && syncedJiggle == gJiggleMode) return;
    syncedGen = gBuildGen;
    syncedJiggle = gJiggleMode;
    id animCls = CLS("CABasicAnimation");
    id numCls = CLS("NSNumber");
    for (NSUInteger i = 0; i < MCount(gCardViews); i++) {
        id c = MAt(gCardViews, i);
        if (!c || isKind(c, "NSNull")) continue;
        id layer = M(c, "layer");
        if (!layer) continue;
        if (!gJiggleMode) {
            if (responds(layer, "removeAnimationForKey:"))
                MV1(layer, "removeAnimationForKey:", nsstr("lcJiggle"));
            continue;
        }
        if (!animCls || !numCls) continue;
        id anim = responds(animCls, "animationWithKeyPath:")
            ? M1(animCls, "animationWithKeyPath:", nsstr("transform.rotation.z"))
            : NULL;
        if (!anim) continue;
        double amp = (i % 2) ? 0.0244 : -0.0244; // ~1.4deg wobble
        id from = ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), amp);
        id to = ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), -amp);
        MV1(anim, "setFromValue:", from);
        MV1(anim, "setToValue:", to);
        MVD(anim, "setDuration:", 0.143 + (i % 3) * 0.008); // sin(t*22) half-period
        setNativeFrameRate(anim);
        setNativeTiming(anim, "easeInEaseOut");
        MVB(anim, "setAutoreverses:", YES);
        if (responds(anim, "setRepeatCount:"))
            ((void (*)(id, SEL, float))objc_msgSend)(anim, S("setRepeatCount:"), 1e30f);
        MVD(anim, "setTimeOffset:", (i % 2) * 0.06);
        if (responds(layer, "addAnimation:forKey:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(
                layer, S("addAnimation:forKey:"), anim, nsstr("lcJiggle"));
    }
}
static void updateCardLongPressDurations(void) {
    if (!gCardViews) return;
    // Durations only change with the jiggle mode or a rebuild
    // (buildGrid sets them per card, setJiggleMode re-syncs), so
    // skip the full card/subview/gesture walk when neither moved.
    // The stale-duration guard in the long-press handler remains
    // as the last-resort net.
    static NSInteger syncedGen = -1;
    static BOOL syncedJiggle = NO;
    if (syncedGen == gBuildGen && syncedJiggle == gJiggleMode) return;
    syncedGen = gBuildGen;
    syncedJiggle = gJiggleMode;
    for (NSUInteger i = 0; i < MCount(gCardViews); i++) {
        id c = MAt(gCardViews, i);
        if (!c || isKind(c, "NSNull")) continue;
        id subs = M(c, "subviews");
        for (NSUInteger j = 0; j < MCount(subs); j++) {
            id grs = responds(MAt(subs, j), "gestureRecognizers")
                ? M(MAt(subs, j), "gestureRecognizers") : NULL;
            for (NSUInteger k = 0; k < MCount(grs); k++) {
                id gr = MAt(grs, k);
                if (isKind(gr, "UILongPressGestureRecognizer")) {
                    MVD(gr, "setMinimumPressDuration:", gJiggleMode ? 0.05 : 0.9);
                    MVD(gr, "setAllowableMovement:", 24);
                }
            }
        }
    }
}
static void setJiggleMode(BOOL on) {
    if (on && !gEditMode) on = NO; // icon-edit switch gates jiggle
    gJiggleMode = on;
    updatePageVisibility(); // jiggle/drag see every screen
    if (gJiggleTapGesture) MVB(gJiggleTapGesture, "setEnabled:", on);
    if (gJiggleHostTapGesture) MVB(gJiggleHostTapGesture, "setEnabled:", on);
    updateCardLongPressDurations();
    applyWiggleToCards();
    id host = gOverlay ? M(gOverlay, "superview") : NULL;
    if (!host) host = topView();
    if (on && host) {
        CGRect hb = MRect(host, "bounds");
        if (!gJiggleDoneBtn) {
            id btnCls = CLS("UIButton");
            id btn = (btnCls && responds(btnCls, "buttonWithType:"))
                ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(btnCls, S("buttonWithType:"), 0)
                : NULL;
            if (btn) {
                gJiggleDoneBtn = retain(btn);
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    btn, S("setTitle:forState:"),
                    nsstr("\xe5\xae\x8c\xe6\x88\x90"), 0);
                id tc = M(CLS("UIColor"), isDarkMode(host) ? "whiteColor" : "blackColor");
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    btn, S("setTitleColor:forState:"), tc, 0);
                if (CLS("UIColor") && responds(CLS("UIColor"), "colorWithRed:green:blue:alpha:")) {
                    double v = isDarkMode(host) ? 1 : 0;
                    id bg = ((id (*)(id, SEL, double, double, double, double))objc_msgSend)(
                        CLS("UIColor"), S("colorWithRed:green:blue:alpha:"),
                        v, v, v, isDarkMode(host) ? 0.22 : 0.10);
                    MV1(btn, "setBackgroundColor:", bg);
                }
                id layer = M(btn, "layer");
                if (layer) { MVD(layer, "setCornerRadius:", 18); MVB(layer, "setMasksToBounds:", YES); }
                if (responds(btn, "addTarget:action:forControlEvents:"))
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        btn, S("addTarget:action:forControlEvents:"),
                        gHelper, S("jiggleDone:"), 64);
            }
        }
        // Done pill at the bottom center (original jiggle exit,
        // alongside blank tap / floating ball); +/gear hidden
        // while jiggling.
        if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
        if (gSettingsBtn) MVB(gSettingsBtn, "setHidden:", YES);
        if (gJiggleDoneBtn) {
            id tc = M(CLS("UIColor"),
                      isDarkMode(host) ? "whiteColor" : "blackColor");
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                gJiggleDoneBtn, S("setTitleColor:forState:"), tc, 0);
            if (CLS("UIColor") &&
                responds(CLS("UIColor"), "colorWithRed:green:blue:alpha:")) {
                double v = isDarkMode(host) ? 1 : 0;
                id bg = ((id (*)(id, SEL, double, double, double, double))objc_msgSend)(
                    CLS("UIColor"), S("colorWithRed:green:blue:alpha:"),
                    v, v, v, isDarkMode(host) ? 0.22 : 0.10);
                MV1(gJiggleDoneBtn, "setBackgroundColor:", bg);
            }
            MVD(M(gJiggleDoneBtn, "layer"), "setCornerRadius:", 18);
            CGFloat doneY = hb.size.height -
                (isLandscapeSize(hb.size.width, hb.size.height) ? 64 : 96);
            MVRect(gJiggleDoneBtn, "setFrame:",
                   rectMake((hb.size.width - 92) / 2, doneY, 92, 36));
            if (M(gJiggleDoneBtn, "superview") != host)
                MV1(host, "addSubview:", gJiggleDoneBtn);
            MV1(host, "bringSubviewToFront:", gJiggleDoneBtn);
            MVB(gJiggleDoneBtn, "setHidden:", NO);
        }
        // tap blank area exits jiggle (like iOS home screen)
        if (gOverlay && !gJiggleTapGesture) {
            id tapCls = CLS("UITapGestureRecognizer");
            id tap = tapCls ? M(tapCls, "alloc") : NULL;
            if (tap && responds(tap, "initWithTarget:action:")) {
                tap = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                    tap, S("initWithTarget:action:"), gHelper, S("jiggleTap:"));
                if (tap) {
                    MVB(tap, "setCancelsTouchesInView:", NO);
                    if (responds(tap, "setDelegate:")) MV1(tap, "setDelegate:", gHelper);
                    gJiggleTapGesture = retain(tap);
                    MV1(gOverlay, "addGestureRecognizer:", tap);
                    MV(tap, "release");
                }
            }
        }
        // Any blank on the whole host page exits too (header,
        // indicator and dock gaps are outside the overlay scroll
        // view, so an overlay-only tap missed them).
        if (host && gHelper) {
            if (!gJiggleHostTapGesture) {
                id tapCls = CLS("UITapGestureRecognizer");
                id tap = tapCls ? M(tapCls, "alloc") : NULL;
                if (tap && responds(tap, "initWithTarget:action:"))
                    tap = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                        tap, S("initWithTarget:action:"), gHelper, S("jiggleTap:"));
                if (tap) {
                    MVB(tap, "setCancelsTouchesInView:", NO);
                    if (responds(tap, "setDelegate:")) MV1(tap, "setDelegate:", gHelper);
                    gJiggleHostTapGesture = retain(tap);
                    MV(tap, "release");
                }
            }
            if (gJiggleHostTapGesture) {
                id cur = M(gJiggleHostTapGesture, "view");
                if (cur && cur != host)
                    MV1(cur, "removeGestureRecognizer:", gJiggleHostTapGesture);
                if (cur != host)
                    MV1(host, "addGestureRecognizer:", gJiggleHostTapGesture);
            }
        }
    } else {
        if (gJiggleDoneBtn) MVB(gJiggleDoneBtn, "setHidden:", YES);
            // refresh() re-asserts +/gear visibility for the page
        if (gAddBtn) MVB(gAddBtn, "setHidden:", NO);
        if (gSettingsBtn) MVB(gSettingsBtn, "setHidden:", NO);
    }
}
static void helperExitJiggle(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Floating ball tapped: leave jiggle/reorder mode.
    if (gJiggleMode && !gDragging) setJiggleMode(NO);
}
static void helperRunningDotsSync(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Card deck dismissed (kill / kill-all / tap back): the App
    // page underneath gets no appear hook, so re-sync the red
    // dots here. Kill-all posts this BEFORE closing its tasks,
    // and the native task list can lag the close, so also
    // re-check at +0.6s and +1.6s with the cache invalidated;
    // the 1s poll in updateRunningDots is the final net.
    gRunningSetAt = 0;
    updateRunningDots();
    dispatch_after_f(dispatch_time(0, 600000000LL), &_dispatch_main_q,
                     NULL, (void (*)(void *))updateRunningDots);
    dispatch_after_f(dispatch_time(0, 1600000000LL), &_dispatch_main_q,
                     NULL, (void (*)(void *))updateRunningDots);
}
static void helperJiggleDone(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    setJiggleMode(NO);
}
static void helperJiggleTap(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!gJiggleMode || gDragging || !recognizer) return;
    if (gSettingsView && !MB(gSettingsView, "isHidden")) return;
    if (gMenuView && !MB(gMenuView, "isHidden")) return;
    if (gFolderView && !MB(gFolderView, "isHidden") &&
        M(gFolderView, "superview")) return;
    id host = gOverlay ? M(gOverlay, "superview") : NULL;
    if (!host) return;
    CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), host);
    if (gJiggleDoneBtn && !MB(gJiggleDoneBtn, "isHidden")) {
        CGRect f = MRect(gJiggleDoneBtn, "frame");
        if (pt.x >= f.origin.x && pt.x <= f.origin.x + f.size.width &&
            pt.y >= f.origin.y && pt.y <= f.origin.y + f.size.height) return;
    }
    // header buttons are not blank: tapping +/gear keeps jiggle
    id chrome[2] = { gAddBtn, gSettingsBtn };
    for (int i = 0; i < 2; i++) {
        id b = chrome[i];
        if (!b || MB(b, "isHidden") || !responds(b, "convertRect:toView:")) continue;
        CGRect f = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
            b, S("convertRect:toView:"), MRect(b, "bounds"), host);
        if (f.size.width > 0 &&
            pt.x >= f.origin.x && pt.x <= f.origin.x + f.size.width &&
            pt.y >= f.origin.y && pt.y <= f.origin.y + f.size.height)
            return;
    }
    // tap on a card: stay in jiggle; tap elsewhere: exit
    if (gCardViews) {
        for (NSUInteger i = 0; i < MCount(gCardViews); i++) {
            id c = MAt(gCardViews, i);
            if (!c || isKind(c, "NSNull") || MB(c, "isHidden")) continue;
            if (!responds(c, "convertRect:toView:")) continue;
            CGRect f = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
                c, S("convertRect:toView:"), MRect(c, "bounds"), host);
            if (f.size.width <= 0) continue;
            if (pt.x >= f.origin.x && pt.x <= f.origin.x + f.size.width &&
                pt.y >= f.origin.y && pt.y <= f.origin.y + f.size.height)
                return;
        }
    }
    setJiggleMode(NO);
}
static CGPoint tapEventPoint(id event, id view, BOOL *ok) {
    *ok = NO;
    if (!event || !view || !responds(event, "allTouches")) return (CGPoint){0, 0};
    id touches = M(event, "allTouches");
    id touch = (touches && responds(touches, "anyObject"))
        ? M(touches, "anyObject") : NULL;
    if (!touch || !responds(touch, "locationInView:")) return (CGPoint){0, 0};
    *ok = YES;
    (void)view;
    // Window coordinates: the card itself moves while the page is
    // dragged, so view-local points would hide the finger slide.
    return ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        touch, S("locationInView:"), NULL);
}
// Apple-native icon tap/drag: press-down only highlights; the
// action executes on release inside the icon (TouchUpInside),
// never immediately. Sliding the finger (>12pt in window space),
// dragging the page, or tapping while the page is still moving
// cancels it -- anti-mistouch, like the iOS home screen.
static BOOL tapReleaseCancelled(id sender, id event) {
    BOOL cancelled = NO;
    double now = nowSeconds();
    if (gTapDownValid && sender == gTapDownSender) {
        BOOL ok = NO;
        CGPoint pt = tapEventPoint(event, sender, &ok);
        if (ok) {
            CGFloat dx = pt.x - gTapDownPt.x, dy = pt.y - gTapDownPt.y;
            if (dx * dx + dy * dy > 324) cancelled = YES; // >18pt slide (drift-tolerant tap)
        }
        if (gPageDragAt > gTapDownAt) cancelled = YES; // page dragged
    } else if (now - gPageDragAt < 0.4) {
        // No press-down recorded (scroll delayed/cancelled the
        // content touch) but the page was just dragged: the
        // release belongs to the drag, not a tap.
        cancelled = YES;
    }
    gTapDownValid = NO; gTapDownSender = NULL;
    return cancelled;
}
static void helperAppTapped(id self, SEL cmd, id sender, id event) {
    (void)self; (void)cmd;
    if (tapReleaseCancelled(sender, event)) return; // slid off: no launch
    if (nowSeconds() < gSuppressTapUntil) return; // release after long-press
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if (tag < 0 || (NSUInteger)tag >= MCount(gFolders)) return;
    id folder = MAt(gFolders, (NSUInteger)tag);
    if (isFolderToken(folder)) {
        // Folder-settings switch ON: tapping a folder never opens
        // it, it only pops the edit menu (rename / delete /
        // cancel); after executing, tap again for the menu again.
        // Jiggle tap is the same menu-only behavior. Switch OFF
        // and not jiggling: a tap opens the folder as before,
        // and +/- inside the open folder always add/remove
        // (only new-folder creation stays switch-gated).
        if (gFolderLongMode || gJiggleMode) {
            gSelected = tag; showPanel(5);
            return;
        }
        showFolderPanel(folder); return;
    }
    if (gJiggleMode) {
        // Jiggle tap never launches: it pops this app's edit menu
        // so uninstall/rename/etc. can run on app after app
        // without leaving jiggle. This path is the quick tap that
        // beat the 0.05s jiggle long-press recognizer; the usual
        // press is handled on recognizer Ended below, and the
        // suppress window dragEnd sets keeps the two from both
        // firing for one touch. A drag never reaches here (slide
        // cancels the tap above), so sorting pops no menu.
        if (gEditMode) { gSelected = tag; showPanel(0); }
        return;
    }
    launchAppFolderFrom(folder, sender);
}
// ---- launch crossfade (fade in / fade out) ----
// Tapping an icon used to openURL instantly: the host swapped to
// the guest with a hard cut / white-black flash. The user asked
// for a plain fade transition, not an icon zoom: snapshot the
// current screen into a cover window (level +74, below the orb
// at +85, above host and guest -- the same proven layering as
// the multitask dock launch cover), launch FIRST, then fade
// the snapshot out quickly, so the old page fades out while
// the app fades in underneath. The cover must never make the
// launch feel slow: it starts fading as soon as the guest is
// seen (or after a short cap) and the fade itself is brief.
// The launch itself is NOT delayed and the grid is NOT hidden/
// disabled first (v11.9 lesson: pre-hide broke launching);
// touches pass through the cover; a short guard blocks double
// launches. If the snapshot is unavailable, fall back to an
// icon-colored surface that fades in, then fades out the same
// way -- still a fade, never a zoom.
static id gLaunchCoverWin = NULL;   // retained UIWindow
static double gLaunchStartedAt = 0;
static BOOL gLaunchCoverFading = NO;
// Host surface identity captured when the cover is built, for
// the cheap guest-arrival check below (all retained).
static id gLaunchHostWin = NULL;
static id gLaunchHostRoot = NULL;
static id gLaunchHostPresented = NULL;
static BOOL gLaunchHostWasKey = NO;
static void launchCoverRemoveNow(void) {
    cancelDelayed("launchCoverCheck:");
    // Also drop a queued fade-out removal: re-opening during the
    // fade replaces the cover, and the old removal timer would
    // otherwise strip the NEW cover and hard-cut the launch.
    cancelDelayed("launchCoverRemove:");
    if (gLaunchCoverWin) {
        MVB(gLaunchCoverWin, "setHidden:", YES);
        MV(gLaunchCoverWin, "release");
        gLaunchCoverWin = NULL;
    }
    if (gLaunchHostWin) { MV(gLaunchHostWin, "release"); gLaunchHostWin = NULL; }
    if (gLaunchHostRoot) { MV(gLaunchHostRoot, "release"); gLaunchHostRoot = NULL; }
    if (gLaunchHostPresented) {
        MV(gLaunchHostPresented, "release"); gLaunchHostPresented = NULL;
    }
    gLaunchHostWasKey = NO;
    gLaunchCoverFading = NO;
}
static void launchCoverFade(void) {
    if (!gLaunchCoverWin || gLaunchCoverFading) return;
    gLaunchCoverFading = YES;
    cancelDelayed("launchCoverCheck:");
    LCScaleCtx ctx; ctx.view = gLaunchCoverWin; ctx.scale = 1;
    ctx.alpha = 0; ctx.useAlpha = YES;
    // Fade out: old page dissolves, app fades in underneath.
    // Critically damped so the fade has no bounce or overshoot.
    // 0.18s keeps the crossfade clearly visible while entry
    // feels a step quicker than the previous 0.20s.
    if (!nativeSpring(0.18, 0, 1.0, 0, scaleInvoke, &ctx))
        MVD(gLaunchCoverWin, "setAlpha:", 0);
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("launchCoverRemove:"), NULL, 0.22);
    else launchCoverRemoveNow();
}
static void helperLaunchCoverRemove(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    launchCoverRemoveNow();
}
// Cheap guest-arrival check for the launch cover only. The
// full guestForegroundActive() scan (scene/window enumeration
// plus tab-controller search) every 30ms competed on the main
// thread with the guest launch itself. Arrival is instead
// read off the host surface captured at cover build: the host
// window losing key status (guest/multitask took its own key
// window), the host root being replaced, or a new full-screen
// presented VC (classic-mode guest). Anything this misses is
// still released by the short cap in the check below, so the
// cover can never stick; the full scan remains in use for
// every refresh gate, unchanged.
static BOOL launchGuestArrivedFast(void) {
    if (!gLaunchHostWin) return NO;
    if (gLaunchHostWasKey && !MB(gLaunchHostWin, "isKeyWindow"))
        return YES;
    id root = M(gLaunchHostWin, "rootViewController");
    if (root && gLaunchHostRoot && root != gLaunchHostRoot)
        return YES;
    id presented = root ? M(root, "presentedViewController") : NULL;
    if (presented && presented != gLaunchHostPresented &&
        !isAllowedPresented(presented) &&
        viewIsForegroundSized(M(presented, "view")))
        return YES;
    return NO;
}
static void helperLaunchCoverCheck(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gLaunchCoverWin || gLaunchCoverFading) return;
    double elapsed = nowSeconds() - gLaunchStartedAt;
    // Fade the moment the guest surface arrives: the old
    // minimum-hold + settle wait kept the opaque snapshot over
    // an already-launched app and made entry feel slow. The
    // critically damped fade starts gently, so the guest still
    // gets its first frames committed while the snapshot is
    // mostly opaque -- no blank flash, animation retained.
    // The cap releases slow/failed launches sooner too, so a
    // cold guest's own loading surface shows earlier instead
    // of the held old page.
    if (launchGuestArrivedFast() || elapsed >= 0.34) {
        launchCoverFade();
        return;
    }
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("launchCoverCheck:"), NULL, 0.016);
    else launchCoverFade();
}
static BOOL launchReduceMotion(void) {
    BOOL (*fn)(void) = (BOOL (*)(void))dlsym(
        (void *)-2, "UIAccessibilityIsReduceMotionEnabled");
    return fn && fn();
}
// Build the fade cover from the current screen. Returns NO
// (plain instant launch) when anything essential is missing.
static BOOL startLaunchCover(id sender) {
    if (!sender || launchReduceMotion()) return NO;
    id card = M(sender, "superview");
    id win = card ? M(card, "window") : NULL;
    if (!card || !win || MB(win, "isHidden")) return NO;
    id scene = M(win, "windowScene");
    if (!scene) return NO;
    CGRect bounds = MRect(win, "bounds");
    if (bounds.size.width <= 0 || bounds.size.height <= 0) return NO;
    id winCls = CLS("UIWindow");
    if (!winCls || !responds(winCls, "alloc")) return NO;
    id cover = M(winCls, "alloc");
    if (!cover || !responds(cover, "initWithWindowScene:")) {
        if (cover) MV(cover, "release");
        return NO;
    }
    cover = ((id (*)(id, SEL, id))objc_msgSend)(
        cover, S("initWithWindowScene:"), scene);
    if (!cover) return NO;
    MVRect(cover, "setFrame:", bounds);
    MVD(cover, "setWindowLevel:", 74);
    MVB(cover, "setUserInteractionEnabled:", NO);
    MV1(cover, "setAccessibilityIdentifier:",
         nsstr("orbit.grid.launch-cover"));
    MV1(cover, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
    // Snapshot of exactly what is on screen now: showing it is
    // invisible, fading it out is the crossfade into the app.
    id snap = NULL;
    if (responds(win, "snapshotViewAfterScreenUpdates:"))
        snap = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            win, S("snapshotViewAfterScreenUpdates:"), NO);
    BOOL fadeIn = NO;
    if (snap) {
        MVRect(snap, "setFrame:", bounds);
        MVB(snap, "setUserInteractionEnabled:", NO);
        MV1(cover, "addSubview:", snap);
    } else {
        // No snapshot: icon-colored surface, faded in below.
        id surface = M(CLS("UIView"), "alloc");
        if (!surface) { MV(cover, "release"); return NO; }
        surface = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            surface, S("initWithFrame:"), bounds);
        id bg = M(card, "backgroundColor");
        if (bg && responds(bg, "colorWithAlphaComponent:"))
            bg = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                bg, S("colorWithAlphaComponent:"), 1.0);
        if (!bg) {
            id cc = CLS("UIColor");
            bg = (cc && responds(cc, "colorWithWhite:alpha:"))
                ? ((id (*)(id, SEL, CGFloat, CGFloat))objc_msgSend)(
                      cc, S("colorWithWhite:alpha:"), 0.13, 1.0) : NULL;
        }
        if (bg) MV1(surface, "setBackgroundColor:", bg);
        MVB(surface, "setUserInteractionEnabled:", NO);
        MV1(cover, "addSubview:", surface);
        MV(surface, "release");
        fadeIn = YES;
    }
    launchCoverRemoveNow(); // replace any previous cover
    gLaunchCoverWin = cover; // retained (alloc)
    gLaunchStartedAt = nowSeconds();
    gLaunchCoverFading = NO;
    // Capture the host surface for the cheap arrival check.
    gLaunchHostWin = retain(win);
    gLaunchHostWasKey = MB(win, "isKeyWindow");
    id hostRoot = M(win, "rootViewController");
    gLaunchHostRoot = hostRoot ? retain(hostRoot) : NULL;
    id hostPresented = hostRoot
        ? M(hostRoot, "presentedViewController") : NULL;
    gLaunchHostPresented = hostPresented ? retain(hostPresented) : NULL;
    if (fadeIn) MVD(cover, "setAlpha:", 0);
    MVB(cover, "setHidden:", NO);
    if (fadeIn) {
        // Fade in over the grid, then launchCoverFade fades out.
        LCScaleCtx ctx; ctx.view = cover; ctx.scale = 1;
        ctx.alpha = 1; ctx.useAlpha = YES;
        if (!nativeSpring(0.08, 0, 1.0, 0, scaleInvoke, &ctx))
            MVD(cover, "setAlpha:", 1);
    }
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("launchCoverCheck:"), NULL, 0.016);
    else launchCoverFade(); // never leave the cover resident
    return YES;
}
static void launchAppFolderFrom(id folder, id sender) {
    if (!folder) return;
    // One launch at a time while the fade plays (native too);
    // a failed launch frees the guard when the cover fades.
    if (gLaunchCoverWin && !gLaunchCoverFading &&
        nowSeconds() - gLaunchStartedAt < 0.5) return;
    id charset = M(CLS("NSCharacterSet"), "URLQueryAllowedCharacterSet");
    id encoded = charset
        ? M1(folder, "stringByAddingPercentEncodingWithAllowedCharacters:", charset)
        : folder;
    if (!encoded) return;
    id urlStr = M1(nsstr("livecontainer://livecontainer-launch?bundle-name="),
                   "stringByAppendingString:", encoded);
    id urlCls = CLS("NSURL");
    id url = (urlCls && urlStr && responds(urlCls, "URLWithString:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(urlCls, S("URLWithString:"), urlStr)
        : NULL;
    if (!url) return;
    // v11.10: launch FIRST, exactly like v11.7/v11.8. No pre-hide,
    // no gesture disabling: v11.9 hid+disabled UI before openURL
    // and the guest never launched.
    id app = M(CLS("UIApplication"), "sharedApplication");
    if (app && responds(app, "openURL:options:completionHandler:"))
        ((void (*)(id, SEL, id, id, id))objc_msgSend)(
            app, S("openURL:options:completionHandler:"),
            url, M(CLS("NSDictionary"), "dictionary"), NULL);
    // v11.12: mark guest launched only AFTER openURL; from here the
    // refresh gate keeps the plugin hands-off until back on App page.
    gGuestActive = YES;
    // Fade cover AFTER the launch has been issued: building the
    // full-screen snapshot first put its cost in front of the
    // launch and made the tap feel unresponsive. The host has
    // not swapped surfaces within this same tick, so the
    // snapshot still shows the page being left.
    startLaunchCover(sender);
}

// ---- v5: long-press menu / rename / icon / wallpaper (custom panels,
// no UIAlertAction blocks needed in pure C) ----
static void hideMenu(void) {
    gLongMenuShown = NO;
    if (gRenameField) MV(gRenameField, "resignFirstResponder");
    if (gMenuView) {
        MVB(gMenuView, "setHidden:", YES);
        MVB(gMenuView, "setUserInteractionEnabled:", YES);
        resetViewVisual(gMenuView);
    }
}
// Click animation for every App-page button/card/panel: quick
// press-in scale, springy release. Full-screen dim buttons skipped.
static void animatePress(id view, BOOL down) {
    if (!view) return;
    CGRect f = MRect(view, "frame");
    if (f.size.width > 340 && f.size.height > 500) return;
    // Native spring: press-in critically damped, release with
    // the same overshoot the orb / deck buttons use.
    LCScaleCtx ctx; ctx.view = view; ctx.scale = down ? 0.96 : 1.0;
    ctx.alpha = 1; ctx.useAlpha = NO;
    if (nativeSpring(down ? 0.10 : 0.22, 0, down ? 1.0 : 0.88,
                     down ? 0 : 0.15, scaleInvoke, &ctx)) return;
    id uiCls = CLS("UIView");
    if (uiCls && responds(uiCls, "beginAnimations:context:"))
        ((void (*)(id, SEL, id, void *))objc_msgSend)(
            uiCls, S("beginAnimations:context:"), NULL, NULL);
    if (uiCls && responds(uiCls, "setAnimationDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            uiCls, S("setAnimationDuration:"), down ? 0.10 : 0.22);
    if (uiCls && responds(uiCls, "setAnimationBeginsFromCurrentState:"))
        MVB(uiCls, "setAnimationBeginsFromCurrentState:", YES);
    CGFloat sc = down ? 0.96 : 1.0;
    AffineTransform_ tr = {sc, 0, 0, sc, 0, 0};
    if (responds(view, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            view, S("setTransform:"), tr);
    if (uiCls && responds(uiCls, "commitAnimations")) MV(uiCls, "commitAnimations");
}
static void animatePanelIn(id panel) {
    if (!panel) return;
    id uiCls0 = CLS("UIView");
    if (!uiCls0 || !responds(uiCls0, "beginAnimations:context:") ||
        !responds(uiCls0, "commitAnimations")) {
        resetViewVisual(panel); // never leave a panel at alpha 0
        return;
    }
    MVD(panel, "setAlpha:", 0);
    AffineTransform_ tr = {0.95, 0, 0, 0.95, 0, 0};
    if (responds(panel, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            panel, S("setTransform:"), tr);
    LCPanelCtx pctx; pctx.view = panel;
    if (nativeSpring(0.32, 0, 0.86, 0.2, panelInvoke, &pctx)) return;
    id uiCls = CLS("UIView");
    if (uiCls && responds(uiCls, "beginAnimations:context:"))
        ((void (*)(id, SEL, id, void *))objc_msgSend)(
            uiCls, S("beginAnimations:context:"), NULL, NULL);
    if (uiCls && responds(uiCls, "setAnimationDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            uiCls, S("setAnimationDuration:"), 0.34);
    MVD(panel, "setAlpha:", 1);
    AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
    if (responds(panel, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            panel, S("setTransform:"), idtr);
    if (uiCls && responds(uiCls, "commitAnimations")) MV(uiCls, "commitAnimations");
}
static void helperPressDown(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    animatePress(sender, YES);
}
static void helperPressUp(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    animatePress(sender, NO);
}
static void helperCardPressDown(id self, SEL cmd, id sender, id event) {
    (void)self; (void)cmd;
    // Press-down only highlights + records the point; execution
    // waits for release inside (see tapReleaseCancelled).
    BOOL ok = NO;
    gTapDownPt = tapEventPoint(event, sender, &ok);
    gTapDownValid = ok;
    gTapDownSender = sender;
    gTapDownAt = nowSeconds();
    // card button is a transparent overlay: animate the whole card
    animatePress(sender ? M(sender, "superview") : NULL, YES);
}
static void helperCardPressUp(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    animatePress(sender ? M(sender, "superview") : NULL, NO);
}
static id makePanelButton(id parent, const char *title, CGRect f, const char *action) {
    id btnCls = CLS("UIButton");
    id btn = (btnCls && responds(btnCls, "buttonWithType:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(btnCls, S("buttonWithType:"), 1)
        : NULL;
    if (!btn) return NULL;
    MVRect(btn, "setFrame:", f);
    if (responds(btn, "setTitle:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitle:forState:"), nsstr(title), 0);
    // Menu/panel action titles bold: regular weight reads too faint
    // on the frosted panel. Settings rows override the font after
    // creation, so their look is unchanged.
    if (title && title[0]) {
        id lbl = M(btn, "titleLabel");
        id fontCls = CLS("UIFont");
        if (lbl && fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(lbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 17));
    }
    if (responds(btn, "addTarget:action:forControlEvents:")) {
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper, S(action), 64);
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper,
            S("pressDown:"), 1);
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper,
            S("pressUp:"), 64 | 128 | 256);
    }
    MV1(parent, "addSubview:", btn);
    return btn;
}

static void showPanel(NSInteger panelMode) { // 0 menu, 1 rename,
    // 2 confirm uninstall, 3 confirm reset-data (edit switch only),
    // 5 folder menu, 6 confirm delete folder
    if (guestForegroundActive()) return;
    id view = topView();
    if (!view) return;
    CGRect bounds = MRect(view, "bounds");
    if (!gMenuView) {
        gMenuView = M(CLS("UIView"), "alloc");
        if (gMenuView) gMenuView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gMenuView, S("initWithFrame:"), bounds));
        if (!gMenuView) return;
        id dim = M(CLS("UIColor"), "blackColor");
        if (dim && responds(dim, "colorWithAlphaComponent:"))
            dim = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                dim, S("colorWithAlphaComponent:"), 0.35);
        MV1(gMenuView, "setBackgroundColor:", dim);
    }
    // clear previous panel content (snapshot index loop, anti-hang)
    id subs = M(gMenuView, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    gRenameField = NULL;
    gPrivacyField = NULL;
    gPrivacyField2 = NULL;
    // Tap the dim outside the panel to cancel. Without this the
    // full-screen dim had no exit at all if the panel ever landed
    // off-screen (size change) -- grey screen, dead clicks. During
    // a drag-threshold menu the dim interaction is disabled, so
    // this never intercepts the in-flight drag touch.
    makePanelButton(gMenuView, "", bounds, "menuCancel:");

    CGFloat pw = 280;
    CGFloat ph = (panelMode == 1) ? 190 :
                 (panelMode == 9 ? 54 + ((NSInteger)MCount(gFolderDefs) + 2) * 52 :
                 (panelMode == 0 ? 426 :
                 (panelMode == 5 ? 218 :
                 (panelMode == 7 ? 232 :
                 (panelMode == 8 ? 284 : 232)))));
    if (ph > bounds.size.height - 70) ph = bounds.size.height - 70;
    if (ph < 190) ph = 190;
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    if (py < 8) py = 8;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    stylePanelGlass(panel, pw, ph, view);
    MV1(gMenuView, "addSubview:", panel);
    animatePanelIn(panel);
    MV(panel, "release");

    id title = M(CLS("UILabel"), "alloc");
    if (title) {
        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            title, S("initWithFrame:"), rectMake(16, 14, pw - 32, 24));
        id nm = panelMode == 7 ? nsstr("隐私解锁") :
                panelMode == 8 ? nsstr("设置隐私密码") :
                panelMode == 9 ? nsstr("添加到文件夹") :
                (gSelected >= 0 && (NSUInteger)gSelected < MCount(gNames))
            ? MAt(gNames, (NSUInteger)gSelected) : nsstr("");
        MV1(title, "setText:", nm);
        MVL(title, "setTextAlignment:", 1);
        id fontCls = CLS("UIFont");
        if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(title, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 16));
        MV1(panel, "addSubview:", title);
        MV(title, "release");
    }
    if (panelMode == 1) {
        id field = M(CLS("UITextField"), "alloc");
        if (field) {
            field = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                field, S("initWithFrame:"), rectMake(16, 54, pw - 32, 40));
            MVL(field, "setBorderStyle:", 3);
            MV1(field, "setBackgroundColor:",
                panelChipColor(isDarkMode(view)));
            MV1(field, "setTextColor:", M(CLS("UIColor"), "labelColor"));
            id cur = NULL;
            {
                id custom = loadCustomNames();
                if (gSelected >= 0 &&
                    (NSUInteger)gSelected < MCount(gFolders)) {
                    id selItem = MAt(gFolders, (NSUInteger)gSelected);
                    if (isFolderToken(selItem)) {
                        id def = folderDefByToken(selItem);
                        cur = def ? M1(def, "objectForKey:",
                                       nsstr("name")) : NULL;
                    } else {
                        cur = custom ? M1(custom, "objectForKey:",
                                          selItem) : NULL;
                    }
                    if (!cur) cur = MAt(gNames, (NSUInteger)gSelected);
                }
            }
            MV1(field, "setText:", cur);
            MV1(panel, "addSubview:", field);
            gRenameField = field; // owned by panel hierarchy
            MV(field, "becomeFirstResponder");
        }
        makePanelButton(panel, "\xe4\xbf\x9d\xe5\xad\x98", rectMake(16, 116, 118, 44),
                        "renameSave:");
        makePanelButton(panel, "\xe5\x8f\x96\xe6\xb6\x88", rectMake(146, 116, 118, 44), "menuCancel:");
    } else if (panelMode == 0) {
        // edit-switch long-press menu: rename / icon / reset data
        // (back to just-installed state) / uninstall / adjust
        // position (jiggle drag) / cancel
        makePanelButton(panel, "改名称", rectMake(16, 54, pw - 32, 44), "menuRename:");
        makePanelButton(panel, "改图标", rectMake(16, 106, pw - 32, 44), "menuIcon:");
        makePanelButton(panel, "恢复数据", rectMake(16, 158, pw - 32, 44), "menuResetData:");
        id delBtn = makePanelButton(panel, "卸载", rectMake(16, 210, pw - 32, 44), "menuUninstall:");
        if (delBtn && responds(delBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                delBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "systemRedColor"), 0);
        makePanelButton(panel, "添加到文件夹", rectMake(16, 262, pw - 32, 44), "menuAddToFolder:");
        makePanelButton(panel, "调节位置", rectMake(16, 314, pw - 32, 44), "menuAdjust:");
        makePanelButton(panel, "取消", rectMake(16, 366, pw - 32, 44), "menuCancel:");
    } else if (panelMode == 9) {
        // zContainer-style single-column folder picker
        CGFloat by = 54;
        // Privacy: only list folders on the same side (privacy
        // screen vs normal screens) as the selected app, so a
        // privacy app's icon/name never leaks into a normal
        // folder preview and vice versa.
        id selItem = (gSelected >= 0 &&
            (NSUInteger)gSelected < MCount(gFolders))
            ? MAt(gFolders, (NSUInteger)gSelected) : NULL;
        BOOL selPrivacy = isPrivacyToken(selItem);
        for (NSUInteger fi = 0; fi < MCount(gFolderDefs); fi++) {
            id def = MAt(gFolderDefs, fi);
            id ftoken = tokenForFolderId(
                M1(def, "objectForKey:", nsstr("id")));
            if (isPrivacyToken(ftoken) != selPrivacy) continue;
            id fname = M1(def, "objectForKey:", nsstr("name"));
            const char *utf = fname && responds(fname, "UTF8String")
                ? ((const char *(*)(id, SEL))objc_msgSend)(fname, S("UTF8String"))
                : "文件夹";
            id b = makePanelButton(panel, utf ? utf : "文件夹",
                rectMake(16, by, pw - 32, 44), "menuAddToFolderPick:");
            if (b) MVL(b, "setTag:", (NSInteger)fi);
            by += 52;
        }
        id nb = makePanelButton(panel, "新建文件夹",
            rectMake(16, by, pw - 32, 44), "menuAddToFolderPick:");
        if (nb) MVL(nb, "setTag:", -1);
        makePanelButton(panel, "取消",
            rectMake(16, by + 52, pw - 32, 44), "menuCancel:");
    } else if (panelMode == 5) {
        // folder long-press menu: rename / delete / cancel only
        // (tap opens the folder; no open row here)
        makePanelButton(panel, "重命名", rectMake(16, 54, pw - 32, 44), "menuFolderRename:");
        id delBtn = makePanelButton(panel, "删除文件夹", rectMake(16, 106, pw - 32, 44), "menuFolderDelete:");
        if (delBtn && responds(delBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                delBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "systemRedColor"), 0);
        makePanelButton(panel, "取消", rectMake(16, 158, pw - 32, 44), "menuCancel:");
    } else if (panelMode == 7 || panelMode == 8) {
        // 7 = verify custom password, 8 = set/change it.
        // Secure fields; password itself is never stored, only a
        // salted SHA-256 hash in custom.plist.
        id hint = M(CLS("UILabel"), "alloc");
        if (hint) {
            hint = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                hint, S("initWithFrame:"), rectMake(16, 40, pw - 32, 20));
            MV1(hint, "setText:", nsstr(panelMode == 7
                ? "请输入自定义密码解锁"
                : "至少 4 位，关闭隐私空间时需要输入"));
            MVL(hint, "setTextAlignment:", 1);
            id hf = CLS("UIFont");
            if (hf && responds(hf, "systemFontOfSize:"))
                MV1(hint, "setFont:",
                    ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        hf, S("systemFontOfSize:"), 12));
            MV1(hint, "setTextColor:",
                M(CLS("UIColor"), "secondaryLabelColor"));
            MV1(panel, "addSubview:", hint);
            MV(hint, "release");
        }
        for (int fi = 0; fi < (panelMode == 8 ? 2 : 1); fi++) {
            id field = M(CLS("UITextField"), "alloc");
            if (!field) continue;
            field = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                field, S("initWithFrame:"),
                rectMake(16, 68 + fi * 52, pw - 32, 40));
            MVL(field, "setBorderStyle:", 3);
            MV1(field, "setBackgroundColor:",
                panelChipColor(isDarkMode(view)));
            MV1(field, "setTextColor:", M(CLS("UIColor"), "labelColor"));
            MVB(field, "setSecureTextEntry:", YES);
            MVL(field, "setAutocapitalizationType:", 0);
            MVL(field, "setAutocorrectionType:", 1);
            if (responds(field, "setPlaceholder:"))
                MV1(field, "setPlaceholder:",
                    nsstr(fi == 0 ? "自定义密码" : "再次输入确认"));
            MV1(panel, "addSubview:", field);
            if (fi == 0) gPrivacyField = field;
            else gPrivacyField2 = field;
            if (fi == 0) MV(field, "becomeFirstResponder");
        }
        CGFloat by = panelMode == 8 ? 188 : 136;
        makePanelButton(panel, panelMode == 8 ? "保存" : "解锁",
                        rectMake(16, by, 118, 44),
                        panelMode == 8 ? "privacySetSave:"
                                       : "privacyPassOK:");
        makePanelButton(panel, "取消", rectMake(146, by, 118, 44),
                        "privacyCancel:");
    } else {
        // confirm panel (2 uninstall / 3 reset data / 6 delete folder)
        id msg = M(CLS("UILabel"), "alloc");
        if (msg) {
            msg = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                msg, S("initWithFrame:"), rectMake(20, 48, pw - 40, 76));
            MV1(msg, "setText:", nsstr(panelMode == 2
                ? "将删除该应用及其全部数据，此操作不可恢复。"
                : (panelMode == 6
                   ? "删除文件夹后，里面的应用会回到 App 页面，应用和数据都保留。"
                   : "将清空该应用的全部数据，恢复到刚安装状态，应用本身保留。此操作不可恢复。")));
            MVL(msg, "setTextAlignment:", 1);
            MVL(msg, "setNumberOfLines:", 0);
            id mf = CLS("UIFont");
            if (mf && responds(mf, "systemFontOfSize:"))
                MV1(msg, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    mf, S("systemFontOfSize:"), 14));
            MV1(msg, "setTextColor:", M(CLS("UIColor"), "labelColor"));
            MV1(panel, "addSubview:", msg);
            MV(msg, "release");
        }
        id okBtn = makePanelButton(panel,
            panelMode == 2 ? "卸载" : (panelMode == 6 ? "删除" : "恢复数据"),
            rectMake(16, 140, 118, 44),
            panelMode == 2 ? "uninstallConfirm:"
                           : (panelMode == 6 ? "folderDeleteConfirm:"
                                             : "resetDataConfirm:"));
        if (okBtn && responds(okBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                okBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "systemRedColor"), 0);
        makePanelButton(panel, "取消", rectMake(146, 140, 118, 44), "menuCancel:");
    }
    if (M(gMenuView, "superview") != view) {
        MV(gMenuView, "removeFromSuperview");
        MV1(view, "addSubview:", gMenuView);
    }
    if (!rectEqual(MRect(gMenuView, "frame"), bounds))
        MVRect(gMenuView, "setFrame:", bounds);
    resetViewVisual(gMenuView);
    MVB(gMenuView, "setUserInteractionEnabled:", YES);
    MVB(gMenuView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gMenuView);
}
static void presentPicker(void) {
    if (guestForegroundActive()) return;
    id vc = topVC();
    id pickerCls = CLS("UIImagePickerController");
    if (!vc || !pickerCls) return;
    id picker = M(pickerCls, "alloc");
    if (!picker) return;
    picker = ((id (*)(id, SEL))objc_msgSend)(picker, S("init"));
    if (!picker) return;
    MVL(picker, "setSourceType:", 0); // photo library
    MV1(picker, "setDelegate:", gHelper);
    if (responds(vc, "presentViewController:animated:completion:"))
        ((void (*)(id, SEL, id, BOOL, id))objc_msgSend)(
            vc, S("presentViewController:animated:completion:"), picker, YES, NULL);
    MV(picker, "release");
}

// ---- folders: open panel / rename / delete / move out ----
// Deleting a folder or moving an app out edits the page assignment
// (members take the folder's slot) AND the grid arrays by hand, so
// the apps come back immediately where the folder was. A rescan
// cannot do this: the raw scan is unchanged, so scanDone discards
// it and the apps would only reappear after relaunching the host.
static void hideFolderPanel(void) {
    if (gFolderView) {
        MVB(gFolderView, "setHidden:", YES);
        MVB(gFolderView, "setUserInteractionEnabled:", YES);
        resetViewVisual(gFolderView);
    }
}
static void dissolveFolder(id def) {
    if (!def) return;
    id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
    id apps = folderApps(def);
    // members take the folder's place in the page assignment
    if (gPages && token) {
        for (NSUInteger pg = 0; pg < MCount(gPages); pg++) {
            id page = MAt(gPages, pg);
            for (NSUInteger j = 0; j < MCount(page); j++) {
                id e = MAt(page, j);
                if (e && responds(e, "isEqual:") &&
                    ((BOOL (*)(id, SEL, id))objc_msgSend)(e, S("isEqual:"), token)) {
                    if (responds(page, "removeObjectAtIndex:"))
                        ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                            page, S("removeObjectAtIndex:"), j);
                    for (NSInteger k = (NSInteger)MCount(apps) - 1; k >= 0; k--)
                        if (responds(page, "insertObject:atIndex:"))
                            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                                page, S("insertObject:atIndex:"),
                                MAt(apps, (NSUInteger)k), j);
                    pg = MCount(gPages); // break outer
                    break;
                }
            }
        }
    }
    // Members rejoin the grid arrays at the folder's slot by hand
    // (same unchanged-scan trap as move-out; see insertGridAppItem).
    NSInteger folderIdx = gridIndexOfItem(token);
    if (folderIdx >= 0) removeGridItemAtIndex(folderIdx);
    NSInteger at = folderIdx >= 0 ? folderIdx : (NSInteger)MCount(gFolders);
    for (NSUInteger k = 0; k < MCount(apps); k++)
        insertGridAppItem(MAt(apps, k), at + (NSInteger)k);
    if (gFolderDefs && responds(gFolderDefs, "removeObject:"))
        MV1(gFolderDefs, "removeObject:", def);
    saveFolderDefs();
    saveOrder();
    hideMenu();
    hideFolderPanel();
    gSelected = -1;
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
}
static void showFolderPanel(id token) {
    if (guestForegroundActive()) return;
    id def = folderDefByToken(token);
    id view = topView();
    if (!def || !view) return;
    if (gFolderOpenId) MV(gFolderOpenId, "release");
    gFolderOpenId = retain(M1(def, "objectForKey:", nsstr("id")));
    CGRect bounds = MRect(view, "bounds");
    if (!gFolderView) {
        gFolderView = M(CLS("UIView"), "alloc");
        if (gFolderView) gFolderView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gFolderView, S("initWithFrame:"), bounds));
        if (!gFolderView) return;
        id dim = M(CLS("UIColor"), "blackColor");
        if (dim && responds(dim, "colorWithAlphaComponent:"))
            dim = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                dim, S("colorWithAlphaComponent:"), 0.18);
        MV1(gFolderView, "setBackgroundColor:", dim);
    }
    id subs = M(gFolderView, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    makePanelButton(gFolderView, "", bounds, "folderClose:");
    id apps = folderApps(def);
    NSUInteger count = MCount(apps);
    // Folder grid: 3 columns, vertical scroll (no paging).
    NSInteger cols = 3;
    CGFloat cellH = 104;
    NSInteger rows = count
        ? (NSInteger)((count + cols - 1) / cols) : 1;
    CGFloat pw = bounds.size.width - 16;
    if (pw > 420) pw = 420;
    CGFloat gridH = rows * cellH;
    CGFloat ph = 76 + gridH + 16;
    CGFloat maxPh = bounds.size.height - 64;
    if (ph > maxPh) { ph = maxPh; gridH = ph - 92; }
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    if (py < 8) py = 8;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    // Opened-folder background: mode-adaptive MICRO-translucent
    // dynamic base. No frost/blur material here: the system thin
    // material rendered as a near-opaque milky white/black panel
    // on device. The previous faint alphas were then too clear
    // (cards behind competed with folder contents), so use a
    // substantially denser mode base (translucent black in dark,
    // translucent white in light) plus the member icon average
    // color through cardColorFromBase (same saturation/mode
    // rendering as app cards). User still found that a touch
    // too clear on device, so raise both layers a little:
    // combined opacity is roughly 0.86-0.88, still micro-
    // translucent with dynamic tint. Empty folders keep the
    // denser mode base.
    {
        BOOL dark = isDarkMode(view);
        BOOL hasWall = gWallOn && (gWallLoaded ? (gWallImage != NULL)
                                               : fileExists(wallpaperPath()));
        id cls = CLS("UIColor");
        id base = (cls && responds(cls, "colorWithRed:green:blue:alpha:"))
            ? ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                cls, S("colorWithRed:green:blue:alpha:"),
                dark ? 0.05 : 1.0, dark ? 0.05 : 1.0, dark ? 0.07 : 1.0,
                dark ? 0.68 : 0.72)
            : NULL;
        MV1(panel, "setBackgroundColor:", base);
        id dyn = cardColorFromBase(folderBaseColor(def), dark, hasWall, NULL);
        if (dyn && responds(dyn, "colorWithAlphaComponent:"))
            dyn = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                dyn, S("colorWithAlphaComponent:"),
                hasWall ? (dark ? 0.48 : 0.44) : (dark ? 0.54 : 0.50));
        if (!dyn && cls && responds(cls, "colorWithRed:green:blue:alpha:"))
            dyn = ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                cls, S("colorWithRed:green:blue:alpha:"),
                dark ? 0.08 : 1.0, dark ? 0.08 : 1.0, dark ? 0.10 : 1.0,
                dark ? 0.42 : 0.38);
        if (dyn) {
            id tintView = M(CLS("UIView"), "alloc");
            if (tintView) {
                tintView = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    tintView, S("initWithFrame:"), rectMake(0, 0, pw, ph));
                MV1(tintView, "setBackgroundColor:", dyn);
                MVB(tintView, "setUserInteractionEnabled:", NO);
                MVD(M(tintView, "layer"), "setCornerRadius:", 18);
                MVB(tintView, "setClipsToBounds:", YES);
                MV1(panel, "addSubview:", tintView);
                MV(tintView, "release");
            }
        }
        id layer = M(panel, "layer");
        if (layer) {
            MVD(layer, "setCornerRadius:", 18);
            MVD(layer, "setBorderWidth:", 1);
            id bc = M(cls, "whiteColor");
            if (bc && responds(bc, "colorWithAlphaComponent:"))
                bc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    bc, S("colorWithAlphaComponent:"), dark ? 0.30 : 0.45);
            id cg = bc ? M(bc, "CGColor") : NULL;
            if (cg && responds(layer, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
        }
        MVB(panel, "setClipsToBounds:", YES);
    }
    // Blank area inside the panel also exits the folder; title,
    // scroll grid, app cells and title-row buttons sit above it.
    makePanelButton(panel, "", rectMake(0, 0, pw, ph), "folderClose:");
    MV1(gFolderView, "addSubview:", panel);
    animatePanelIn(panel);
    MV(panel, "release");
    id fontCls = CLS("UIFont");
    // Title row: folder name on the left, add (+) / remove (-)
    // buttons at the far right of the same row.
    id title = M(CLS("UILabel"), "alloc");
    if (title) {
        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            title, S("initWithFrame:"), rectMake(20, 14, pw - 140, 28));
        MV1(title, "setText:", M1(def, "objectForKey:", nsstr("name")));
        MVL(title, "setTextAlignment:", 0); // left
        if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(title, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 19));
        MV1(title, "setTextColor:", M(CLS("UIColor"), "labelColor"));
        MV1(panel, "addSubview:", title);
        MV(title, "release");
    }
    id sub = M(CLS("UILabel"), "alloc");
    if (sub) {
        sub = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            sub, S("initWithFrame:"), rectMake(20, 44, pw - 140, 20));
        MV1(sub, "setText:", folderCountText(count));
        MVL(sub, "setTextAlignment:", 0); // left, under the name
        if (fontCls && responds(fontCls, "systemFontOfSize:"))
            MV1(sub, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("systemFontOfSize:"), 13));
        MV1(sub, "setTextColor:", M(CLS("UIColor"), "secondaryLabelColor"));
        MV1(panel, "addSubview:", sub);
        MV(sub, "release");
    }
    {
        // Remove / add at the far right of the title row (minus
        // left, plus right), two 38pt buttons 16pt apart, 16pt
        // from the right edge, vertically centered on the
        // name+count block. No colored background or border:
        // plain labelColor icons only. Once a folder is open,
        // +/- add/remove always work: the folder-settings switch
        // does not gate them (it only decides tap-to-edit vs
        // tap-to-open and new-folder creation).
        const char *acts[2] = { "folderRemoveTapped:", "folderAddTapped:" };
        const char *syms[2] = { "minus", "plus" };
        const char *falls[2] = { "-", "+" };
        for (int k = 0; k < 2; k++) {
            CGFloat bx = pw - 16 - 38 - (1 - k) * (38 + 16);
            id b = makePanelButton(panel, "", rectMake(bx, 17, 38, 38), acts[k]);
            if (!b) continue;
            setBtnIcon(b, syms[k], falls[k]);
            MV1(b, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
            id layer = M(b, "layer");
            MVD(layer, "setCornerRadius:", 19);
            MVD(layer, "setBorderWidth:", 0);
            MVB(b, "setClipsToBounds:", YES);
            MVB(b, "setEnabled:", YES);
            MVD(b, "setAlpha:", 1.0);
        }
    }
    {
        id scroll = M(gridScrollViewClass(), "alloc");
        if (scroll) {
            scroll = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                scroll, S("initWithFrame:"),
                rectMake(20, 76, pw - 40, gridH));
            hideScrollIndicators(scroll);
            tuneNativeScroll(scroll, NO);
            MVB(scroll, "setPagingEnabled:", NO);
            CGSize cs; cs.width = pw - 40;
            cs.height = rows * cellH;
            if (responds(scroll, "setContentSize:"))
                ((void (*)(id, SEL, CGSize))objc_msgSend)(
                    scroll, S("setContentSize:"), cs);
            MV1(panel, "addSubview:", scroll);
            // Blank grid area (empty slots / gaps) exits too;
            // member cells are added above this layer.
            // Scroll pan cancels the button, so scrolling is intact.
            makePanelButton(scroll, "",
                rectMake(0, 0, pw - 40, rows * cellH),
                "folderClose:");
            CGFloat availW = pw - 40;
            CGFloat stepX = availW / cols;
            id folderCustomNames = loadCustomNames(); // once, not per member
            id folderRunningSet = runningAppSet();
            for (NSUInteger i = 0; i < count; i++) {
                id appFolder = MAt(apps, i);
                CGFloat cx = (i % (NSUInteger)cols) * stepX;
                CGFloat cy = (i / (NSUInteger)cols) * cellH;
                id cell = M(CLS("UIView"), "alloc");
                if (!cell) continue;
                cell = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    cell, S("initWithFrame:"), rectMake(cx, cy, stepX, cellH));
                MV1(scroll, "addSubview:", cell);
                id iv = M(CLS("UIImageView"), "alloc");
                if (iv) {
                    CGFloat iconSize = stepX - 30;
                    if (iconSize > 62) iconSize = 62;
                    if (iconSize < 44) iconSize = 44;
                    iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        iv, S("initWithFrame:"),
                        rectMake((stepX - iconSize) / 2, 8,
                                 iconSize, iconSize));
                    id icon = folderMemberIcon(appFolder);
                    if (icon) MV1(iv, "setImage:", icon);
                    else MV1(iv, "setBackgroundColor:",
                             M(CLS("UIColor"), "systemGray4Color"));
                    MVL(iv, "setContentMode:", 1);
                    MVD(M(iv, "layer"), "setCornerRadius:", 13);
                    MVB(iv, "setClipsToBounds:", YES);
                    MVB(iv, "setUserInteractionEnabled:", NO);
                    MV1(cell, "addSubview:", iv);
                    MV(iv, "release");
                    // soft-red blinking dot at the cell's
                    // bottom-right when open in background
                    id dot = makeRunningDot(stepX, cellH);
                    if (dot) {
                        MV1(dot, "setAccessibilityIdentifier:", appFolder);
                        BOOL dotShow = setHas(folderRunningSet, appFolder);
                        MVB(dot, "setHidden:", !dotShow);
                        setRunningDotBlink(dot, dotShow);
                        MV1(cell, "addSubview:", dot);
                        MV(dot, "release");
                    }
                }
                id nl = M(CLS("UILabel"), "alloc");
                if (nl) {
                    nl = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                        nl, S("initWithFrame:"), rectMake(2, 72, stepX - 4, 32));
                    id mn = gAppNameMap
                        ? M1(gAppNameMap, "objectForKey:", appFolder) : NULL;
                    id cn = folderCustomNames
                        ? M1(folderCustomNames, "objectForKey:", appFolder) : NULL;
                    MV1(nl, "setText:", cn ? cn : (mn ? mn : appFolder));
                    MVL(nl, "setTextAlignment:", 1);
                    MVL(nl, "setNumberOfLines:", 2);
                    if (fontCls && responds(fontCls, "systemFontOfSize:"))
                        MV1(nl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                            fontCls, S("systemFontOfSize:"), 12));
                    MV1(nl, "setTextColor:", M(CLS("UIColor"), "labelColor"));
                    MVB(nl, "setUserInteractionEnabled:", NO);
                    MV1(cell, "addSubview:", nl);
                    MV(nl, "release");
                }
                id btnCls = CLS("UIButton");
                id btn = (btnCls && responds(btnCls, "buttonWithType:"))
                    ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                          btnCls, S("buttonWithType:"), 0) : NULL;
                if (btn) {
                    MVRect(btn, "setFrame:", rectMake(0, 0, stepX, cellH));
                    MVL(btn, "setTag:", (NSInteger)i);
                    if (responds(btn, "addTarget:action:forControlEvents:")) {
                        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                            btn, S("addTarget:action:forControlEvents:"),
                            gHelper, S("folderMemberTapped:event:"), 64); // TouchUpInside only
                        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                            btn, S("addTarget:action:forControlEvents:"),
                            gHelper, S("cardPressDown:event:"), 1);
                        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                            btn, S("addTarget:action:forControlEvents:"),
                            gHelper, S("cardPressUp:"), 64 | 128 | 256);
                    }
                    MV1(cell, "addSubview:", btn);
                }
                MV(cell, "release");
            }
            MV(scroll, "release");
        }
    }
    // Add/remove buttons in the title row open their pickers (no
    // long-press needed); rename/delete live on long-press of the
    // folder card; tap blank closes.
    if (M(gFolderView, "superview") != view) {
        MV(gFolderView, "removeFromSuperview");
        MV1(view, "addSubview:", gFolderView);
    }
    if (!rectEqual(MRect(gFolderView, "frame"), bounds))
        MVRect(gFolderView, "setFrame:", bounds);
    resetViewVisual(gFolderView);
    MVB(gFolderView, "setUserInteractionEnabled:", YES);
    MVB(gFolderView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gFolderView);
}

// Reliable in-folder add/remove (drag-into-folder proved flaky):
// open folder -> tap the + / - cell -> tap an app in the list to
// add it / move it out. No long-press needed either way.
static BOOL appInAnyFolder(id appFolder) {
    if (!appFolder || !gFolderDefs) return NO;
    for (NSUInteger i = 0; i < MCount(gFolderDefs); i++)
        if (arrContains(folderApps(MAt(gFolderDefs, i)), appFolder))
            return YES;
    return NO;
}
static void showFolderPickerPanel(BOOL removeMode) {
    // +/- inside an open folder are not gated by the folder
    // switch: opening the folder is enough to add/remove.
    if (guestForegroundActive()) return;
    id def = folderDefById(gFolderOpenId);
    id view = topView();
    if (!def || !view || !gFolderView) return;
    if (gFolderAddCandidates) MV(gFolderAddCandidates, "release");
    gFolderAddCandidates = retain(M(CLS("NSMutableArray"), "array"));
    if (removeMode) {
        // already-joined members, in folder order
        id members = folderApps(def);
        for (NSUInteger i = 0; i < MCount(members); i++)
            MV1(gFolderAddCandidates, "addObject:", MAt(members, i));
    } else {
        for (NSUInteger i = 0; i < MCount(gFolders); i++) {
            id f = MAt(gFolders, i);
            if (!f || isFolderToken(f) || appInAnyFolder(f)) continue;
            if (gPrivacyMode && isPrivacyToken(f)) continue;
            MV1(gFolderAddCandidates, "addObject:", f);
        }
    }
    CGRect bounds = MRect(view, "bounds");
    id subs = M(gFolderView, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    makePanelButton(gFolderView, "", bounds, "folderAddBack:");
    NSUInteger count = MCount(gFolderAddCandidates);
    CGFloat pw = bounds.size.width - 48;
    if (pw > 360) pw = 360;
    CGFloat rowH = 56;
    CGFloat listH = count ? count * rowH : 56;
    CGFloat maxListH = bounds.size.height - 220;
    if (listH > maxListH) listH = maxListH;
    CGFloat ph = 64 + listH + 60;
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    if (py < 8) py = 8;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    stylePanelGlass(panel, pw, ph, view);
    MV1(gFolderView, "addSubview:", panel);
    animatePanelIn(panel);
    MV(panel, "release");
    id fontCls = CLS("UIFont");
    id title = M(CLS("UILabel"), "alloc");
    if (title) {
        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            title, S("initWithFrame:"), rectMake(16, 12, pw - 32, 26));
        MV1(title, "setText:", nsstr(removeMode ? "移出文件夹的软件"
                                                : "添加软件到文件夹"));
        MVL(title, "setTextAlignment:", 1);
        if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(title, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 17));
        MV1(title, "setTextColor:", M(CLS("UIColor"), "labelColor"));
        MV1(panel, "addSubview:", title);
        MV(title, "release");
    }
    id sub = M(CLS("UILabel"), "alloc");
    if (sub) {
        sub = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            sub, S("initWithFrame:"), rectMake(16, 38, pw - 32, 18));
        MV1(sub, "setText:", count
            ? nsstr(removeMode ? "点选软件即可移出" : "点选软件即可加入")
            : nsstr(removeMode ? "文件夹里没有软件" : "没有可添加的软件"));
        MVL(sub, "setTextAlignment:", 1);
        if (fontCls && responds(fontCls, "systemFontOfSize:"))
            MV1(sub, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("systemFontOfSize:"), 12));
        MV1(sub, "setTextColor:", M(CLS("UIColor"), "secondaryLabelColor"));
        MV1(panel, "addSubview:", sub);
        MV(sub, "release");
    }
    id scroll = M(gridScrollViewClass(), "alloc");
    if (scroll) {
        scroll = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            scroll, S("initWithFrame:"), rectMake(12, 64, pw - 24, listH));
        hideScrollIndicators(scroll);
        tuneNativeScroll(scroll, NO);
        CGSize cs; cs.width = pw - 24; cs.height = count * rowH;
        if (responds(scroll, "setContentSize:"))
            ((void (*)(id, SEL, CGSize))objc_msgSend)(
                scroll, S("setContentSize:"), cs);
        MV1(panel, "addSubview:", scroll);
        id custom = loadCustomNames();
        for (NSUInteger i = 0; i < count; i++) {
            id appFolder = MAt(gFolderAddCandidates, i);
            CGFloat ry = i * rowH;
            id iv = M(CLS("UIImageView"), "alloc");
            if (iv) {
                iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    iv, S("initWithFrame:"), rectMake(6, ry + 7, 42, 42));
                id icon = folderMemberIcon(appFolder);
                if (icon) MV1(iv, "setImage:", icon);
                else MV1(iv, "setBackgroundColor:",
                         M(CLS("UIColor"), "systemGray4Color"));
                MVL(iv, "setContentMode:", 1);
                MVD(M(iv, "layer"), "setCornerRadius:", 10);
                MVB(iv, "setClipsToBounds:", YES);
                MVB(iv, "setUserInteractionEnabled:", NO);
                MV1(scroll, "addSubview:", iv);
                MV(iv, "release");
            }
            id nl = M(CLS("UILabel"), "alloc");
            if (nl) {
                nl = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    nl, S("initWithFrame:"),
                    rectMake(58, ry + 6, pw - 24 - 58 - 36, 24));
                id mn = gAppNameMap
                    ? M1(gAppNameMap, "objectForKey:", appFolder) : NULL;
                id cn = custom ? M1(custom, "objectForKey:", appFolder) : NULL;
                MV1(nl, "setText:", cn ? cn : (mn ? mn : appFolder));
                if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                    MV1(nl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("boldSystemFontOfSize:"), 15));
                MV1(nl, "setTextColor:", M(CLS("UIColor"), "labelColor"));
                MVB(nl, "setUserInteractionEnabled:", NO);
                MV1(scroll, "addSubview:", nl);
                MV(nl, "release");
            }
            id vl = M(CLS("UILabel"), "alloc");
            if (vl) {
                vl = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    vl, S("initWithFrame:"),
                    rectMake(58, ry + 30, pw - 24 - 58 - 36, 18));
                id ver = gAppVerMap
                    ? M1(gAppVerMap, "objectForKey:", appFolder) : NULL;
                MV1(vl, "setText:", (ver && !isKind(ver, "NSNull")) ? ver : nsstr(""));
                if (fontCls && responds(fontCls, "systemFontOfSize:"))
                    MV1(vl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("systemFontOfSize:"), 12));
                MV1(vl, "setTextColor:", M(CLS("UIColor"), "secondaryLabelColor"));
                MVB(vl, "setUserInteractionEnabled:", NO);
                MV1(scroll, "addSubview:", vl);
                MV(vl, "release");
            }
            id plus = M(CLS("UIImageView"), "alloc");
            if (plus) {
                plus = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    plus, S("initWithFrame:"),
                    rectMake(pw - 24 - 30, ry + 16, 24, 24));
                id img = symbolImage(removeMode ? "minus.circle.fill"
                                                : "plus.circle.fill");
                if (img) MV1(plus, "setImage:", img);
                MV1(plus, "setTintColor:", M(CLS("UIColor"),
                    removeMode ? "systemRedColor" : "systemBlueColor"));
                MVB(plus, "setUserInteractionEnabled:", NO);
                MV1(scroll, "addSubview:", plus);
                MV(plus, "release");
            }
            id btnCls = CLS("UIButton");
            id btn = (btnCls && responds(btnCls, "buttonWithType:"))
                ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                      btnCls, S("buttonWithType:"), 0) : NULL;
            if (btn) {
                MVRect(btn, "setFrame:", rectMake(0, ry, pw - 24, rowH));
                MVL(btn, "setTag:", (NSInteger)i);
                if (responds(btn, "addTarget:action:forControlEvents:")) {
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        btn, S("addTarget:action:forControlEvents:"),
                        gHelper, S(removeMode ? "folderRemovePick:"
                                              : "folderAddPick:"), 64);
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        btn, S("addTarget:action:forControlEvents:"),
                        gHelper, S("pressDown:"), 1);
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        btn, S("addTarget:action:forControlEvents:"),
                        gHelper, S("pressUp:"), 64 | 128 | 256);
                }
                MV1(scroll, "addSubview:", btn);
            }
        }
        MV(scroll, "release");
    }
    makePanelButton(panel, "返回文件夹",
                    rectMake(16, ph - 52, pw - 32, 40), "folderAddBack:");
    if (M(gFolderView, "superview") != view) {
        MV(gFolderView, "removeFromSuperview");
        MV1(view, "addSubview:", gFolderView);
    }
    if (!rectEqual(MRect(gFolderView, "frame"), bounds))
        MVRect(gFolderView, "setFrame:", bounds);
    resetViewVisual(gFolderView);
    MVB(gFolderView, "setUserInteractionEnabled:", YES);
    MVB(gFolderView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gFolderView);
}
static void showFolderAddPanel(void) { showFolderPickerPanel(NO); }
static void showFolderRemovePanel(void) { showFolderPickerPanel(YES); }
static void helperFolderAddTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showFolderAddPanel();
}
static void helperFolderRemoveTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showFolderRemovePanel();
}
static void helperFolderAddBack(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id def = folderDefById(gFolderOpenId);
    if (def) showFolderPanel(tokenForFolderId(gFolderOpenId));
    else hideFolderPanel();
}
static void helperFolderAddPick(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag") || !gFolderAddCandidates) return;
    NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if (idx < 0 || (NSUInteger)idx >= MCount(gFolderAddCandidates)) return;
    id appFolder = retain(MAt(gFolderAddCandidates, (NSUInteger)idx));
    id def = folderDefById(gFolderOpenId);
    id apps = folderApps(def);
    if (!def || !apps || !appFolder) {
        if (appFolder) MV(appFolder, "release");
        return;
    }
    if (appInAnyFolder(appFolder) || gridIndexOfItem(appFolder) < 0) {
        // stale picker (scan finished meanwhile): rebuild folder view
        showFolderPanel(tokenForFolderId(gFolderOpenId));
        MV(appFolder, "release");
        return;
    }
    MV1(apps, "addObject:", appFolder);
    saveFolderDefs();
    // Remove from grid arrays + every page by hand. Do NOT rely on
    // rescan: an unchanged raw scan returns early and skips
    // injectFoldersIntoGrid, leaving the app on the grid.
    removeGridItemAtIndex(gridIndexOfItem(appFolder));
    if (gPages) {
        for (NSUInteger pg = 0; pg < MCount(gPages); pg++) {
            id page = MAt(gPages, pg);
            if (page && responds(page, "removeObject:"))
                MV1(page, "removeObject:", appFolder);
        }
    }
    updateFolderItemData(def);
    saveOrder();
    gSelected = -1;
    gFolderMemberIdx = -1;
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
    gaShowToast(nsstr("已加入文件夹"), 2.0);
    // back to the folder, showing the new member right away
    showFolderPanel(tokenForFolderId(gFolderOpenId));
    MV(appFolder, "release");
}
static void helperFolderClose(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    hideFolderPanel();
}
static void helperMenuFolderRename(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    // rename the open folder (from panel) or the selected card
    id def = folderDefById(gFolderOpenId);
    if (def && gFolderView && !MB(gFolderView, "isHidden")) {
        NSInteger idx = gridIndexOfItem(
            tokenForFolderId(M1(def, "objectForKey:", nsstr("id"))));
        if (idx >= 0) gSelected = idx;
    }
    hideFolderPanel();
    showPanel(1);
}
static void helperMenuFolderDelete(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id def = folderDefById(gFolderOpenId);
    if (def && gFolderView && !MB(gFolderView, "isHidden")) {
        NSInteger idx = gridIndexOfItem(
            tokenForFolderId(M1(def, "objectForKey:", nsstr("id"))));
        if (idx >= 0) gSelected = idx;
    }
    hideFolderPanel();
    showPanel(6);
}
static void helperFolderDeleteConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id def = NULL;
    if (gSelected >= 0 && (NSUInteger)gSelected < MCount(gFolders))
        def = folderDefByToken(MAt(gFolders, (NSUInteger)gSelected));
    if (!def) def = folderDefById(gFolderOpenId);
    dissolveFolder(def);
}
static id folderMemberFolder(void) {
    id def = folderDefById(gFolderOpenId);
    id apps = folderApps(def);
    if (!apps || gFolderMemberIdx < 0 ||
        (NSUInteger)gFolderMemberIdx >= MCount(apps)) return NULL;
    return MAt(apps, (NSUInteger)gFolderMemberIdx);
}
static void helperFolderMemberTapped(id self, SEL cmd, id sender, id event) {
    (void)self; (void)cmd;
    if (tapReleaseCancelled(sender, event)) return; // slid off: no launch
    if (nowSeconds() < gSuppressTapUntil) return;
    if (!sender || !responds(sender, "tag")) return;
    gFolderMemberIdx = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    id appFolder = folderMemberFolder();
    if (!appFolder) return;
    // No instant hideFolderPanel: the launch zoom cover expands
    // over the folder panel (native folder launch), and the
    // lifecycle/go-home cancel paths hide the panel on return.
    // If the launch fails the panel is still there, like native.
    launchAppFolderFrom(appFolder, sender);
}
// Move one member out: it rejoins the grid right after its folder.
// Returns to the folder panel (still open, count updated) so more
// apps can be removed in a row, mirroring the add flow.
static void removeFolderMember(id appFolder) {
    id def = folderDefById(gFolderOpenId);
    id apps = folderApps(def);
    if (!def || !apps || !appFolder || !arrContains(apps, appFolder)) {
        if (def) showFolderPanel(tokenForFolderId(gFolderOpenId));
        return;
    }
    if (responds(apps, "removeObject:")) MV1(apps, "removeObject:", appFolder);
    saveFolderDefs();
    id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
    BOOL placed = NO;
    if (gPages && token) {
        for (NSUInteger pg = 0; pg < MCount(gPages) && !placed; pg++) {
            id page = MAt(gPages, pg);
            for (NSUInteger j = 0; j < MCount(page); j++) {
                id e = MAt(page, j);
                if (e && responds(e, "isEqual:") &&
                    ((BOOL (*)(id, SEL, id))objc_msgSend)(e, S("isEqual:"), token)) {
                    if (!arrContains(page, appFolder) &&
                        responds(page, "insertObject:atIndex:"))
                        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                            page, S("insertObject:atIndex:"), appFolder, j + 1);
                    placed = YES;
                    break;
                }
            }
        }
    }
    if (!placed && gPages && MCount(gPages)) {
        // folder token missing from pages (inconsistent state):
        // land on the current screen end instead of vanishing
        NSInteger pg = gCurrentPage;
        if (pg < 0) pg = 0;
        if (pg > displayPageCount() - 1) pg = displayPageCount() - 1;
        id page = MAt(gPages, (NSUInteger)realForDisplayPage(pg));
        if (page && !arrContains(page, appFolder))
            MV1(page, "addObject:", appFolder);
    }
    // Put the app back into the grid arrays right after its folder
    // by hand, mirroring the add flow. The old path only edited
    // gPages and rescanned: refresh() rebuilt (and marked built)
    // the old arrays, buildGrid's page repair dropped the app
    // from gPages, and the unchanged raw scan was then discarded
    // by scanDone -- so the app only reappeared after relaunch.
    NSInteger folderIdx = gridIndexOfItem(token);
    insertGridAppItem(appFolder,
                      folderIdx >= 0 ? folderIdx + 1
                                     : (NSInteger)MCount(gFolders));
    updateFolderItemData(def);
    saveOrder();
    gaShowToast(nsstr("已移出文件夹"), 2.0);
    gFolderMemberIdx = -1;
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
    showFolderPanel(tokenForFolderId(gFolderOpenId));
}
static void helperFolderRemovePick(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag") || !gFolderAddCandidates) return;
    NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if (idx < 0 || (NSUInteger)idx >= MCount(gFolderAddCandidates)) return;
    id appFolder = retain(MAt(gFolderAddCandidates, (NSUInteger)idx));
    removeFolderMember(appFolder);
    MV(appFolder, "release");
}
static void helperNewFolderTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    loadEditModeOnce();
    if (!gFolderLongMode) return; // switch off: no new folders
    id def = createFolderDef(NULL, NULL);
    if (!def) return;
    saveFolderDefs();
    if (gFolders && gPages) {
        appendFolderItem(def);
        NSInteger pg = gCurrentPage;
        if (pg < 0) pg = 0;
        if (pg > displayPageCount() - 1) pg = displayPageCount() - 1;
        id page = MAt(gPages, (NSUInteger)realForDisplayPage(pg));
        id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
        if (page && token && !arrContains(page, token))
            MV1(page, "addObject:", token);
        reorderArraysToPages();
        saveOrder();
    }
    privacyDisarmRestoreWindow(); // explicit user action
    hideSettings();
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
    gaShowToast(nsstr("已新建文件夹，打开文件夹点右上角加号即可放入"), 3.5);
}

// ---- v7: single settings panel ----
static void hideSettings(void) {
    // Post-auth restore window: stray hide paths (lifecycle /
    // refresh landing after the Face ID reply) must not take the
    // just-restored panel away. Explicit closes disarm first.
    if (privacyRestoreWindowActive()) return;
    if (gSettingsView) {
        MVB(gSettingsView, "setHidden:", YES);
        MVB(gSettingsView, "setUserInteractionEnabled:", YES);
        resetViewVisual(gSettingsView);
    }
}
static BOOL showSettingsPanel(void) {
    // Never show the settings (privacy switch) while Face ID is
    // up, whatever stray caller asks; auth completion restores it.
    if (gPrivacyAuthBusy) return NO;
    // Grid overlay actually on screen is direct evidence we are
    // on the App page; a background-kept-alive guest window made
    // guestForegroundActive() false-positive here and the panel
    // silently never reappeared after privacy open/close.
    if (guestForegroundActive() && !overlayOnScreen()) return NO;
    // Overlay on screen: its superview is the proven App-page host
    // view. hostView() can pick a different VC view right after
    // Face ID teardown, landing the panel in a view that is not in
    // any window -- restored on paper, invisible in fact.
    id view = overlayOnScreen() ? M(gOverlay, "superview") : NULL;
    if (!view) view = hostView();
    if (!view) view = topView();
    if (!view) return NO;
    CGRect bounds = MRect(view, "bounds");
    if (!gSettingsView) {
        gSettingsView = M(CLS("UIView"), "alloc");
        if (gSettingsView) gSettingsView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gSettingsView, S("initWithFrame:"), bounds));
        if (!gSettingsView) return NO;
        id dim = M(CLS("UIColor"), "blackColor");
        if (dim && responds(dim, "colorWithAlphaComponent:"))
            dim = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                dim, S("colorWithAlphaComponent:"), 0.35);
        MV1(gSettingsView, "setBackgroundColor:", dim);
    }
    id subs = M(gSettingsView, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    gNewFolderBtn = NULL;
    gPrivacySwitch = NULL;
    loadEditModeOnce();
    // tap outside to close: full-screen dim button behind panel
    makePanelButton(gSettingsView, "", bounds, "settingsClose:");
    CGFloat pw = 304;
    CGFloat phFull = 392;
    CGFloat ph = phFull;
    if (ph > bounds.size.height - 80)
        ph = bounds.size.height - 80;
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return NO;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    stylePanelGlass(panel, pw, ph, view);
    MV1(gSettingsView, "addSubview:", panel);
    // Rows live in a scroll view: in landscape the panel is shorter
    // than the full row stack, and clamped fixed-y rows used to be
    // clipped/unreachable (display scheme + home rows off-panel).
    id content = M(gridScrollViewClass(), "alloc");
    if (content) content = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        content, S("initWithFrame:"),
        rectMake(0, 0, pw, ph));
    if (!content) content = panel;
    else {
        MV1(panel, "addSubview:", content);
        if (responds(content, "setContentSize:"))
            ((void (*)(id, SEL, CGSize))objc_msgSend)(content,
                S("setContentSize:"), (CGSize){pw, phFull});
        hideScrollIndicators(content);
        tuneNativeScroll(content, NO);
        if (responds(content, "setContentOffset:"))
            ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                content, S("setContentOffset:"), (CGPoint){0, 0});
        MV(content, "release");
    }
    if (MB(gSettingsView, "isHidden") &&
        !privacyRestoreWindowActive()) animatePanelIn(panel);
    else resetViewVisual(panel); // restore: visible immediately
    MV(panel, "release");
    id fontCls = CLS("UIFont");
    // No panel title: simple-mode and grid-mode share the top row.
    {
    id rowLabel = M(CLS("UILabel"), "alloc");
    if (rowLabel) {
        rowLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            rowLabel, S("initWithFrame:"), rectMake(158, 16, 50, 32));
        MV1(rowLabel, "setText:", nsstr("\xe7\xbd\x91\xe6\xa0\xbc")); // grid
        MVL(rowLabel, "setTextAlignment:", 1);
        if (fontCls && responds(fontCls, "systemFontOfSize:"))
            MV1(rowLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("systemFontOfSize:"), 20));
        MV1(content, "addSubview:", rowLabel);
        MV(rowLabel, "release");
    }
    id sw = M(CLS("UISwitch"), "alloc");
    if (sw) {
        sw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            sw, S("initWithFrame:"), rectMake(216, 16, 51, 31));
        MVB(sw, "setOn:", gEnabled);
        if (responds(sw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                sw, S("addTarget:action:forControlEvents:"),
                gHelper, S("gridSwitchChanged:"), 4096); // valueChanged
        MV1(content, "addSubview:", sw);
        MV(sw, "release");
    }
    }
    {
    id editLabel = M(CLS("UILabel"), "alloc");
    if (editLabel) {
        editLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            editLabel, S("initWithFrame:"), rectMake(20, 96, 200, 32));
        // long-press to change icon / name
        MV1(editLabel, "setText:", nsstr("\xe4\xbf\xae\xe6\x94\xb9\xe5\x9b\xbe\xe6\xa0\x87"));
        MV1(content, "addSubview:", editLabel);
        MV(editLabel, "release");
    }
    id esw = M(CLS("UISwitch"), "alloc");
    if (esw) {
        esw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            esw, S("initWithFrame:"), rectMake(pw - 16 - 51, 96, 51, 31));
        MVB(esw, "setOn:", gEditMode);
        if (responds(esw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                esw, S("addTarget:action:forControlEvents:"),
                gHelper, S("editSwitchChanged:"), 4096); // valueChanged
        MV1(content, "addSubview:", esw);
        MV(esw, "release");
    }
    }
    {
    // Folder row, directly above the wallpaper row, same one-row
    // form as wallpaper: label + new-folder button + long-press
    // switch behind it. Switch on = long-press a folder pops
    // rename/delete, off = no menu (tap to open, drag reorder
    // and drop-into-folder unaffected).
    id folderLabel = M(CLS("UILabel"), "alloc");
    if (folderLabel) {
        folderLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            folderLabel, S("initWithFrame:"), rectMake(20, 140, 92, 32));
        MV1(folderLabel, "setText:", nsstr("文件夹设置")); // folder settings
        MV1(content, "addSubview:", folderLabel);
        MV(folderLabel, "release");
    }
    id fsw = M(CLS("UISwitch"), "alloc");
    if (fsw) {
        fsw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            fsw, S("initWithFrame:"), rectMake(pw - 16 - 51, 140, 51, 31));
        MVB(fsw, "setOn:", gFolderLongMode);
        if (responds(fsw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                fsw, S("addTarget:action:forControlEvents:"),
                gHelper, S("folderSwitchChanged:"), 4096);
        MV1(content, "addSubview:", fsw);
        MV(fsw, "release");
    }
    {
        id nfBtn = makePanelButton(content, "新建文件夹",
                        rectMake(120, 138, 101, 36), "newFolderTapped:");
        if (nfBtn) {
            MV1(nfBtn, "setBackgroundColor:", panelChipColor(isDarkMode(view)));
            if (responds(nfBtn, "setTitleColor:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    nfBtn, S("setTitleColor:forState:"),
                    M(CLS("UIColor"), "labelColor"), 0);
            MVD(M(nfBtn, "layer"), "setCornerRadius:", 12);
            MVB(nfBtn, "setClipsToBounds:", YES);
            // Long-press-folder switch off = cannot create a
            // new folder: button greyed out and disabled.
            MVB(nfBtn, "setEnabled:", gFolderLongMode);
            MVD(nfBtn, "setAlpha:", gFolderLongMode ? 1.0 : 0.35);
            gNewFolderBtn = nfBtn; // owned by panel hierarchy
            id nlbl = M(nfBtn, "titleLabel");
            if (nlbl && fontCls && responds(fontCls, "systemFontOfSize:"))
                MV1(nlbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    fontCls, S("systemFontOfSize:"), 15));
            // adaptive: shrink to fit instead of truncating
            if (nlbl) {
                MVB(nlbl, "setAdjustsFontSizeToFitWidth:", YES);
                if (responds(nlbl, "setMinimumScaleFactor:"))
                    MVD(nlbl, "setMinimumScaleFactor:", 0.65);
                MVL(nlbl, "setLineBreakMode:", 4);
            }
        }
    }
    }
    {
    // v11.17: layout scheme selector (two / three / four)
    id layoutLabel = M(CLS("UILabel"), "alloc");
    if (layoutLabel) {
        layoutLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            layoutLabel, S("initWithFrame:"), rectMake(20, 228, 96, 32));
        MV1(layoutLabel, "setText:", nsstr("\xe6\x98\xbe\xe7\xa4\xba\xe6\x96\xb9\xe6\xa1\x88")); // display scheme
        MV1(content, "addSubview:", layoutLabel);
        MV(layoutLabel, "release");
    }
    {
        const char *titles[4] = {"2", "3", "4", "原生"};
        const NSInteger tags[4] = {0, 3, 1, 4};
        CGFloat segW = (pw - 124 - 16 - 24) / 4;
        for (NSInteger i = 0; i < 4; i++) {
            id seg = makePanelButton(content, titles[i],
                        rectMake(124 + i * (segW + 8), 226, segW, 36),
                        "layoutTapped:");
            if (seg) {
                MVL(seg, "setTag:", tags[i]);
                BOOL sel = (gLayoutMode == tags[i]);
                MV1(seg, "setBackgroundColor:",
                    sel ? M(CLS("UIColor"), "systemBlueColor")
                        : panelChipColor(isDarkMode(view)));
                if (responds(seg, "setTitleColor:forState:"))
                    ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                        seg, S("setTitleColor:forState:"),
                        sel ? M(CLS("UIColor"), "whiteColor")
                            : M(CLS("UIColor"), "labelColor"), 0);
                MVD(M(seg, "layer"), "setCornerRadius:", 10);
                MVB(seg, "setClipsToBounds:", YES);
                id fcls = CLS("UIFont");
                id lbl = M(seg, "titleLabel");
                if (lbl && fcls && responds(fcls, "systemFontOfSize:"))
                    MV1(lbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fcls, S("systemFontOfSize:"), 13));
            }
        }
    }
    }
    {
    // Wallpaper-settings row (above display scheme): label + two
    // choices directly behind it -- change / clear. No secondary
    // menu. Aligned with the long-press-folder row above: same
    // label width (92), buttons start at the new-folder button's
    // x (120) and end flush with the switch's right edge, same
    // chip background, 36pt height, radius 12, 13pt label.
    id wallLabel = M(CLS("UILabel"), "alloc");
    if (wallLabel) {
        wallLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            wallLabel, S("initWithFrame:"), rectMake(20, 184, 92, 32));
        MV1(wallLabel, "setText:", nsstr("\xe5\xa3\x81\xe7\xba\xb8\xe8\xae\xbe\xe7\xbd\xae")); // wallpaper settings
        MV1(content, "addSubview:", wallLabel);
        MV(wallLabel, "release");
    }
    {
        const char *wtitles[2] = {
            "\xe6\x9b\xb4\xe6\x8d\xa2\xe5\xa3\x81\xe7\xba\xb8", // change wallpaper (4 chars, matches clear)
            "\xe6\xb8\x85\xe9\x99\xa4\xe5\xa3\x81\xe7\xba\xb8"}; // clear wallpaper
        const NSInteger wtags[2] = {2, 3}; // change / clear
        CGFloat segW2 = (pw - 120 - 16 - 8) / 2;
        for (NSInteger i = 0; i < 2; i++) {
            id seg = makePanelButton(content, wtitles[i],
                        rectMake(120 + i * (segW2 + 8), 182, segW2, 36),
                        "wallModeTapped:");
            if (!seg) continue;
            MVL(seg, "setTag:", wtags[i]);
            MV1(seg, "setBackgroundColor:", panelChipColor(isDarkMode(view)));
            if (responds(seg, "setTitleColor:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    seg, S("setTitleColor:forState:"),
                    M(CLS("UIColor"), "labelColor"), 0);
            MVD(M(seg, "layer"), "setCornerRadius:", 12);
            MVB(seg, "setClipsToBounds:", YES);
            id lbl = M(seg, "titleLabel");
            if (lbl && fontCls && responds(fontCls, "systemFontOfSize:"))
                MV1(lbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    fontCls, S("systemFontOfSize:"), 13));
        }
    }
    }
    {
    // Simple-mode and grid-mode share the top row (no title);
    // gesture row below them. Base rows below grid shift +8.
    {
        id subs = M(content, "subviews");
        NSUInteger sn = MCount(subs);
        for (NSUInteger i = 0; i < sn; i++) {
            id v = MAt(subs, i);
            CGRect f = MRect(v, "frame");
            if (f.origin.y >= 96) {
                f.origin.y += 8;
                MVRect(v, "setFrame:", f);
            }
        }
    }
    id navLabel = M(CLS("UILabel"), "alloc");
    if (navLabel) {
        navLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            navLabel, S("initWithFrame:"), rectMake(22, 16, 50, 32));
        MV1(navLabel, "setText:", nsstr("\xe7\xae\x80\xe7\xba\xa6")); // simple
        MVL(navLabel, "setTextAlignment:", 1);
        if (fontCls && responds(fontCls, "systemFontOfSize:"))
            MV1(navLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("systemFontOfSize:"), 20));
        MV1(content, "addSubview:", navLabel);
        MV(navLabel, "release");
    }
    id nsw = M(CLS("UISwitch"), "alloc");
    if (nsw) {
        nsw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            nsw, S("initWithFrame:"), rectMake(80, 16, 51, 31));
        MVB(nsw, "setOn:", gNavMode);
        if (responds(nsw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                nsw, S("addTarget:action:forControlEvents:"),
                gHelper, S("navSwitchChanged:"), 4096);
        MV1(content, "addSubview:", nsw);
        MV(nsw, "release");
    }
    // Gesture (floating-ball long-press) settings switch,
    // directly below the grid-mode switch.
    id orbLabel = M(CLS("UILabel"), "alloc");
    if (orbLabel) {
        orbLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            orbLabel, S("initWithFrame:"), rectMake(20, 60, 200, 32));
        MV1(orbLabel, "setText:", nsstr("\xe6\x89\x8b\xe5\x8a\xbf\xe8\xae\xbe\xe7\xbd\xae"));
        MV1(content, "addSubview:", orbLabel);
        MV(orbLabel, "release");
    }
    id osw = M(CLS("UISwitch"), "alloc");
    if (osw) {
        osw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            osw, S("initWithFrame:"), rectMake(pw - 16 - 51, 60, 51, 31));
        MVB(osw, "setOn:", gOrbLongSettings);
        if (responds(osw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                osw, S("addTarget:action:forControlEvents:"),
                gHelper, S("orbLongSwitchChanged:"), 4096);
        MV1(content, "addSubview:", osw);
        MV(osw, "release");
    }
    }
    {
    // Privacy-space row: ON hides the privacy screen entirely;
    // turning it OFF requires Face ID or the custom password.
    // The password can only be set/changed while privacy space
    // is OFF; while ON the button is greyed out and disabled.
    id privLabel = M(CLS("UILabel"), "alloc");
    if (privLabel) {
        privLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            privLabel, S("initWithFrame:"), rectMake(20, 280, 92, 32));
        MV1(privLabel, "setText:", nsstr("隐私空间"));
        MV1(content, "addSubview:", privLabel);
        MV(privLabel, "release");
    }
    id passBtn = makePanelButton(content, "设置密码",
                    rectMake(120, 278, 101, 36), "privacyPassTapped:");
    if (passBtn) {
        MV1(passBtn, "setBackgroundColor:",
            panelChipColor(isDarkMode(view)));
        if (responds(passBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                passBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "labelColor"), 0);
        MVD(M(passBtn, "layer"), "setCornerRadius:", 12);
        MVB(passBtn, "setClipsToBounds:", YES);
        id plbl = M(passBtn, "titleLabel");
        if (plbl && fontCls && responds(fontCls, "systemFontOfSize:"))
            MV1(plbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("systemFontOfSize:"), 13));
    }
    if (passBtn) {
        MVB(passBtn, "setEnabled:", !gPrivacyMode);
        MVD(passBtn, "setAlpha:", gPrivacyMode ? 0.35 : 1.0);
    }
    id psw = M(CLS("UISwitch"), "alloc");
    if (psw) {
        psw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            psw, S("initWithFrame:"),
            rectMake(pw - 16 - 51, 280, 51, 31));
        MVB(psw, "setOn:", gPrivacyMode);
        if (responds(psw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                psw, S("addTarget:action:forControlEvents:"),
                gHelper, S("privacySwitchChanged:"), 4096);
        MV1(content, "addSubview:", psw);
        gPrivacySwitch = psw;
        MV(psw, "release");
    }
    }
    {
    // Close button: chip background following dark/light mode,
    // no icon, labelColor title enlarged to 20pt bold, radius 10.
    id closeBtn = makePanelButton(content, "\xe5\x85\xb3\xe9\x97\xad",
                    rectMake(16, phFull - 56, pw - 32, 44), "settingsClose:");
    if (closeBtn) {
        MV1(closeBtn, "setBackgroundColor:",
            panelChipColor(isDarkMode(view)));
        if (responds(closeBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                closeBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "labelColor"), 0);
        id lbl = M(closeBtn, "titleLabel");
        if (lbl && fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(lbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 20));
        id layer = M(closeBtn, "layer");
        if (layer) MVD(layer, "setCornerRadius:", 10);
        MVB(closeBtn, "setClipsToBounds:", YES);
    }
    }

    if (M(gSettingsView, "superview") != view) {
        MV(gSettingsView, "removeFromSuperview");
        MV1(view, "addSubview:", gSettingsView);
    }
    if (!rectEqual(MRect(gSettingsView, "frame"), bounds))
        MVRect(gSettingsView, "setFrame:", bounds);
    resetViewVisual(gSettingsView);
    MVB(gSettingsView, "setUserInteractionEnabled:", YES);
    MVB(gSettingsView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gSettingsView);
    // Any successful show satisfies a pending auth restore;
    // cancel its retry so it cannot reopen after a manual close.
    gPrivacySettingsHiddenForAuth = NO;
    gPrivacyRestoreTries = 0;
    cancelDelayed("privacyRestoreRetry:");
    return M(gSettingsView, "superview") &&
           M(gSettingsView, "window") &&
           !MB(gSettingsView, "isHidden") &&
           ((CGFloat (*)(id, SEL))objc_msgSend)(
               gSettingsView, S("alpha")) > 0.05;
}


// ---- privacy auth: Face ID first, custom password fallback ----
// Turning privacy space OFF (and changing the password while one
// exists) requires authentication. Face ID is only attempted when
// the host bundle declares NSFaceIDUsageDescription (requesting it
// without one crashes). A failed face scan retries Face ID; the
// custom password panel only appears after repeated failures
// (or when Face ID is unavailable / locked out). Cancelling the
// Face ID prompt aborts without showing the password panel.
static id gLAContext = NULL;
static NSInteger gPrivacyFaceFails = 0; // consecutive failures
#define PRIVACY_FACE_MAX_FAILS 3
// While Face ID is up the whole settings panel (including the
// privacy switch) is hidden, so the switch never shows through
// or flips visibly during authentication; it is rebuilt with
// the real state only after auth finishes / is cancelled.
static void privacyHideSettingsForAuth(void) {
    // Always arm the restore, even if a refresh already hid the
    // panel: the old "only if visible" gate lost the restore and
    // settings never came back after open/close. Detach the panel
    // entirely (not just hidden) so no refresh/re-front path can
    // show the privacy switch through the Face ID prompt.
    gPrivacySettingsHiddenForAuth = YES;
    gPrivacyRestoreTries = 0;
    if (gSettingsView) {
        MVB(gSettingsView, "setHidden:", YES);
        MVD(gSettingsView, "setAlpha:", 0);
        MVB(gSettingsView, "setUserInteractionEnabled:", NO);
        MV(gSettingsView, "removeFromSuperview");
    }
    if (gPrivacySwitch) MVB(gPrivacySwitch, "setOn:", gPrivacyMode);
}
// Privacy toggle completed (opened directly, or closed after
// Face ID / custom-password verification passed): the settings
// page auto-disappears and must NOT be restored. Disarm the
// post-auth restore window and cancel its retry/assert timers
// so queued lifecycle hooks cannot resurrect the panel, then
// detach it entirely. Tapping the gear reopens it normally
// (showSettingsPanel resets alpha/interaction and re-attaches).
// Cancelled / failed auth does not come through here; those
// paths still restore settings with the real switch state.
static void privacyDismissSettingsAfterApply(void) {
    privacyDisarmRestoreWindow();
    gPrivacySettingsHiddenForAuth = NO;
    gPrivacyRestoreTries = 0;
    cancelDelayed("privacyRestoreRetry:");
    if (gSettingsView) {
        MVB(gSettingsView, "setHidden:", YES);
        MVD(gSettingsView, "setAlpha:", 0);
        MVB(gSettingsView, "setUserInteractionEnabled:", NO);
        MV(gSettingsView, "removeFromSuperview");
    }
}
static BOOL privacySettingsActuallyVisible(void) {
    return gSettingsView && M(gSettingsView, "superview") &&
           M(gSettingsView, "window") &&
           !MB(gSettingsView, "isHidden") &&
           ((CGFloat (*)(id, SEL))objc_msgSend)(
               gSettingsView, S("alpha")) > 0.05;
}
static void privacyArmRestoreWindow(void) {
    gPrivacyRestoreUntil = nowSeconds() + 2.4;
    NSInteger gen = ++gPrivacyRestoreGen;
    if (!gHelper ||
        !responds(gHelper, "performSelector:withObject:afterDelay:"))
        return;
    id numCls = CLS("NSNumber");
    id num = (numCls && responds(numCls, "numberWithInteger:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), gen) : NULL;
    double delays[3] = {0.45, 1.15, 2.0};
    for (int i = 0; i < 3; i++)
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("privacyRestoreAssert:"), num, delays[i]);
}
static void helperPrivacyRestoreAssert(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    NSInteger gen = (arg && responds(arg, "integerValue"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(arg, S("integerValue"))
        : -1;
    if (gen != gPrivacyRestoreGen) return; // superseded / disarmed
    if (!privacyRestoreWindowActive()) return;
    if (gPrivacyAuthBusy || gPrivacyPending) return; // auth/panel owns UI
    if (privacySettingsActuallyVisible()) return;
    // User moved on to another tab / guest: do not pop settings there.
    if (!overlayOnScreen() && pageState() == 0) {
        privacyDisarmRestoreWindow();
        return;
    }
    if (!showSettingsPanel() && privacyRestoreWindowActive() &&
        gHelper &&
        responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("privacyRestoreAssert:"), arg, 0.4);
}
static BOOL privacyRestoreSettingsAfterAuth(void) {
    if (!gPrivacySettingsHiddenForAuth) return NO;
    privacyArmRestoreWindow();
    if (gPrivacyAuthBusy) return YES; // reply restores; keep armed
    if (showSettingsPanel()) {
        gPrivacySettingsHiddenForAuth = NO;
        gPrivacyRestoreTries = 0;
        return YES;
    }
    // Face ID window teardown / host settling can make the first
    // restore miss; retry a few times instead of dropping it.
    // Bounded, and only while still armed for this auth flow.
    if (gPrivacyRestoreTries < 4 && gHelper &&
        responds(gHelper, "performSelector:withObject:afterDelay:")) {
        gPrivacyRestoreTries++;
        cancelDelayed("privacyRestoreRetry:");
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("privacyRestoreRetry:"), NULL, 0.35);
    } else {
        gPrivacySettingsHiddenForAuth = NO;
        gPrivacyRestoreTries = 0;
    }
    return YES;
}
static void helperPrivacyRestoreRetry(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gPrivacySettingsHiddenForAuth || gPrivacyAuthBusy ||
        gPrivacyPending) return;
    // User moved on (other tab / guest) while retries were
    // pending: abandon instead of popping settings over there.
    if (!overlayOnScreen() &&
        (pageState() != 1 || guestForegroundActive())) {
        gPrivacySettingsHiddenForAuth = NO;
        gPrivacyRestoreTries = 0;
        return;
    }
    privacyRestoreSettingsAfterAuth();
}
static void privacyApplyMode(BOOL on) {
    // Privacy screen is display-first: hiding it shifts every
    // normal screen one display page left, showing it shifts
    // them right; keep the user on the same screen (privacy
    // itself lands on home when hidden).
    if (on && gCurrentPage > 0) gCurrentPage--;
    if (!on) gCurrentPage++;
    gPrivacyMode = on;
    gEditLoaded = YES;
    savePrefs();
    if (gCurrentPage < 0) gCurrentPage = 0;
    if (gCurrentPage > displayPageCount() - 1)
        gCurrentPage = displayPageCount() - 1;
    gGridBuilt = NO;
    refresh();
    updatePageIndicator();
    // Open and close (the latter only after Face ID / password
    // verification passed) both end with the settings page
    // auto-disappearing: do not restore or re-show it. Dismiss
    // after refresh so nothing in the rebuild re-fronts it, and
    // disarm the restore window so delayed asserts stay no-ops.
    privacyDismissSettingsAfterApply();
}
static void privacyAuthSucceeded(void) {
    NSInteger pending = gPrivacyPending;
    gPrivacyPending = 0;
    if (pending == 1) privacyApplyMode(NO);
    else if (pending == 2) {
        showPanel(8); // change password; settings stay hidden
        if (!gMenuView || MB(gMenuView, "isHidden"))
            privacyRestoreSettingsAfterAuth(); // panel failed: back
    }
}
static id privacyStoredHash(void) {
    id dict = loadCustomNames();
    id v = dict ? M1(dict, "objectForKey:",
                     nsstr("__privacyPassHash__")) : NULL;
    return (v && isKind(v, "NSString")) ? v : NULL;
}
// Salted SHA-256 (small self-contained implementation; the plain
// password is never persisted).
typedef unsigned int u32_;
static u32_ rotr32(u32_ x, int n) { return (x >> n) | (x << (32 - n)); }
static id privacyHashOf(id text) {
    if (!text || !responds(text, "UTF8String")) return NULL;
    const char *pw = ((const char *(*)(id, SEL))objc_msgSend)(
        text, S("UTF8String"));
    if (!pw) return NULL;
    unsigned char msg[512];
    const char *salt = "LCPrivacy:";
    unsigned long len = 0;
    for (const char *q = salt; *q && len < 400; q++) msg[len++] = *q;
    for (const char *q = pw; *q && len < 400; q++) msg[len++] = *q;
    unsigned long bitLen = len * 8;
    msg[len++] = 0x80;
    while ((len % 64) != 56) msg[len++] = 0;
    for (int i = 7; i >= 0; i--) msg[len++] = (bitLen >> (i * 8)) & 0xff;
    static const u32_ K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    u32_ h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                 0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    for (unsigned long off = 0; off < len; off += 64) {
        u32_ w[64];
        for (int i = 0; i < 16; i++)
            w[i] = (msg[off+i*4] << 24) | (msg[off+i*4+1] << 16) |
                   (msg[off+i*4+2] << 8) | msg[off+i*4+3];
        for (int i = 16; i < 64; i++) {
            u32_ s0 = rotr32(w[i-15],7) ^ rotr32(w[i-15],18) ^ (w[i-15] >> 3);
            u32_ s1 = rotr32(w[i-2],17) ^ rotr32(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        u32_ a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            u32_ S1 = rotr32(e,6) ^ rotr32(e,11) ^ rotr32(e,25);
            u32_ ch = (e & f) ^ (~e & g);
            u32_ t1 = hh + S1 + ch + K[i] + w[i];
            u32_ S0 = rotr32(a,2) ^ rotr32(a,13) ^ rotr32(a,22);
            u32_ mj = (a & b) ^ (a & c) ^ (b & c);
            u32_ t2 = S0 + mj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d;
        h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    char hex[65];
    const char *digits = "0123456789abcdef";
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 8; j++)
            hex[i*8+j] = digits[(h[i] >> (28 - j*4)) & 0xf];
    hex[64] = 0;
    return nsstr(hex);
}
static void privacyPasswordFallback(void) {
    gPrivacyAuthBusy = NO;
    gPrivacyFaceFails = 0;
    if (gLAContext) { MV(gLAContext, "release"); gLAContext = NULL; }
    if (privacyStoredHash()) {
        showPanel(7);
        if (!gMenuView || MB(gMenuView, "isHidden")) {
            gPrivacyPending = 0;
            privacyRestoreSettingsAfterAuth();
        }
        return;
    }
    gPrivacyPending = 0;
    gaShowToast(nsstr("人脸识别不可用，且未设置自定义密码"), 3.0);
    if (!privacyRestoreSettingsAfterAuth())
        showSettingsPanel();
}
static void privacyAuthAborted(void) {
    // User/system cancelled the Face ID prompt: keep privacy
    // space hidden and do NOT drop into password mode.
    gPrivacyAuthBusy = NO;
    gPrivacyFaceFails = 0;
    gPrivacyPending = 0;
    if (gLAContext) { MV(gLAContext, "release"); gLAContext = NULL; }
    if (!privacyRestoreSettingsAfterAuth())
        showSettingsPanel(); // switch back to the real state
}
static void privacyStartFaceID(void);
static void privacyLAReplyMain(void *ctx) {
    long v = (long)ctx;
    gPrivacyAuthBusy = NO;
    if (gLAContext) { MV(gLAContext, "release"); gLAContext = NULL; }
    if (v == 1) { // success
        gPrivacyFaceFails = 0;
        privacyAuthSucceeded();
        return;
    }
    // Failure: v encodes the LAError code as 100 - code.
    long code = 100 - v;
    if (code == -1) { // LAErrorAuthenticationFailed: face not matched
        gPrivacyFaceFails++;
        if (gPrivacyFaceFails < PRIVACY_FACE_MAX_FAILS) {
            privacyStartFaceID(); // retry Face ID, no password yet
            return;
        }
        privacyPasswordFallback(); // repeated failures -> password
        return;
    }
    if (code == -2 || code == -4 || code == -9 || code == -10) {
        // userCancel / systemCancel / appCancel / invalidContext
        privacyAuthAborted();
        return;
    }
    // userFallback, passcodeNotSet, biometryNotAvailable,
    // biometryNotEnrolled, biometryLockout and anything else:
    // Face ID cannot succeed right now, use the custom password.
    privacyPasswordFallback();
}
static void privacyLAReply(void *block, BOOL success, id error) {
    (void)block;
    long v = 1;
    if (!success) {
        long code = 0;
        if (error && responds(error, "code"))
            code = (long)((NSInteger (*)(id, SEL))objc_msgSend)(
                error, S("code"));
        v = 100 - code;
        if (v == 1) v = 100;
    }
    dispatch_async_f(&_dispatch_main_q, (void *)v, privacyLAReplyMain);
}
typedef struct { void *isa; int flags; int reserved;
                 void *invoke; void *descriptor; } LCBlock;
static struct { unsigned long reserved; unsigned long size; }
    gLABlockDesc = {0, sizeof(LCBlock)};
static void privacyStartFaceID(void) {
    if (gPrivacyAuthBusy) return;
    // Host must declare the Face ID usage string, else skip
    // straight to the custom password (never crash the host).
    id bundle = M(CLS("NSBundle"), "mainBundle");
    id info = bundle ? M(bundle, "infoDictionary") : NULL;
    id usage = info ? M1(info, "objectForKey:",
                         nsstr("NSFaceIDUsageDescription")) : NULL;
    if (!usage) { privacyPasswordFallback(); return; }
    dlopen("/System/Library/Frameworks/LocalAuthentication.framework/LocalAuthentication", 2);
    id ctxCls = CLS("LAContext");
    if (!ctxCls) { privacyPasswordFallback(); return; }
    id ctx = M(ctxCls, "alloc");
    if (ctx) ctx = ((id (*)(id, SEL))objc_msgSend)(ctx, S("init"));
    if (!ctx || !responds(ctx, "canEvaluatePolicy:error:") ||
        !responds(ctx, "evaluatePolicy:localizedReason:reply:")) {
        if (ctx) MV(ctx, "release");
        privacyPasswordFallback();
        return;
    }
    BOOL can = ((BOOL (*)(id, SEL, NSInteger, id *))objc_msgSend)(
        ctx, S("canEvaluatePolicy:error:"), 1, NULL); // biometrics
    if (!can) {
        MV(ctx, "release");
        privacyPasswordFallback();
        return;
    }
    // Hide the system fallback button: password mode is only
    // entered after repeated Face ID failures (handled above),
    // never from a single tap/failure in the Face ID prompt.
    if (responds(ctx, "setLocalizedFallbackTitle:"))
        MV1(ctx, "setLocalizedFallbackTitle:", nsstr(""));
    gLAContext = retain(ctx);
    MV(ctx, "release");
    gPrivacyAuthBusy = YES;
    gPrivacyAuthSince = nowSeconds();
    static LCBlock block;
    block.isa = dlsym((void *)-2, "_NSConcreteGlobalBlock");
    block.flags = (1 << 28); // global block
    block.reserved = 0;
    block.invoke = (void *)privacyLAReply;
    block.descriptor = &gLABlockDesc;
    ((void (*)(id, SEL, NSInteger, id, void *))objc_msgSend)(
        gLAContext, S("evaluatePolicy:localizedReason:reply:"), 1,
        nsstr(gPrivacyPending == 2 ? "修改隐私密码需要验证"
                                   : "关闭隐私空间需要验证"),
        &block);
}
static void privacyTryFaceID(void) {
    gPrivacyFaceFails = 0; // fresh auth flow
    privacyStartFaceID();
}
static void helperPrivacySwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    loadEditModeOnce();
    if (gPrivacyAuthBusy || gPrivacyPending == 1 ||
        gPrivacyPending == 2) {
        // Auth already in flight: keep the switch on the real
        // state instead of queueing a second toggle over it.
        if (sender) MVB(sender, "setOn:", gPrivacyMode);
        return;
    }
    BOOL wantOn = sender ? MB(sender, "isOn") : !gPrivacyMode;
    if (wantOn == gPrivacyMode) return;
    if (wantOn) {
        if (!privacyStoredHash()) {
            // First enable needs a custom password as the
            // fallback unlock, set it before hiding anything.
            gPrivacyPending = 3;
            privacyHideSettingsForAuth();
            showPanel(8);
            if (!gMenuView || MB(gMenuView, "isHidden")) {
                gPrivacyPending = 0;
                privacyRestoreSettingsAfterAuth();
            }
            return;
        }
        privacyApplyMode(YES);
    } else {
        // Closing privacy space requires Face ID / password.
        // Hide the settings panel first so the switch does not
        // show / flip during Face ID; it reappears afterwards
        // with the real state.
        if (gPrivacySwitch) MVB(gPrivacySwitch, "setOn:", YES);
        gPrivacyPending = 1;
        privacyHideSettingsForAuth();
        privacyTryFaceID();
    }
}
static void helperPrivacyPassTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    loadEditModeOnce();
    if (gPrivacyMode) {
        gaShowToast(nsstr("开启状态无法设置密码"), 2.0);
        return;
    }
    if (privacyStoredHash()) {
        gPrivacyPending = 2; // change: authenticate first
        privacyHideSettingsForAuth();
        privacyTryFaceID();
    } else {
        gPrivacyPending = 0;
        privacyHideSettingsForAuth();
        showPanel(8);
        if (!gMenuView || MB(gMenuView, "isHidden"))
            privacyRestoreSettingsAfterAuth();
    }
}
static void helperPrivacyPassOK(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id text = gPrivacyField ? M(gPrivacyField, "text") : NULL;
    id stored = privacyStoredHash();
    id hash = privacyHashOf(text);
    BOOL ok = stored && hash && responds(hash, "isEqualToString:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(
            hash, S("isEqualToString:"), stored);
    if (!ok) {
        gaShowToast(nsstr("密码错误"), 2.0);
        if (gPrivacyField) MV1(gPrivacyField, "setText:", nsstr(""));
        return;
    }
    if (gPrivacyField) MV(gPrivacyField, "resignFirstResponder");
    hideMenu();
    privacyAuthSucceeded();
}
static void helperPrivacySetSave(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id t1 = gPrivacyField ? M(gPrivacyField, "text") : NULL;
    id t2 = gPrivacyField2 ? M(gPrivacyField2, "text") : NULL;
    NSUInteger len = (t1 && responds(t1, "length"))
        ? ((NSUInteger (*)(id, SEL))objc_msgSend)(t1, S("length")) : 0;
    if (len < 4) { gaShowToast(nsstr("密码至少 4 位"), 2.0); return; }
    if (!t2 || !responds(t1, "isEqualToString:") ||
        !((BOOL (*)(id, SEL, id))objc_msgSend)(
            t1, S("isEqualToString:"), t2)) {
        gaShowToast(nsstr("两次输入不一致"), 2.0);
        return;
    }
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict && responds(dict, "mutableCopy")) dict = M(dict, "mutableCopy");
    if (!dict) dict = M(CLS("NSMutableDictionary"), "dictionary");
    id hash = privacyHashOf(t1);
    if (dict && hash && responds(dict, "setObject:forKey:")) {
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), hash,
            nsstr("__privacyPassHash__"));
        id path = customPlistPath();
        if (path && responds(dict, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                dict, S("writeToFile:atomically:"), path, YES);
    }
    if (gPrivacyField) MV(gPrivacyField, "resignFirstResponder");
    if (gPrivacyField2) MV(gPrivacyField2, "resignFirstResponder");
    hideMenu();
    NSInteger pending = gPrivacyPending;
    gPrivacyPending = 0;
    gaShowToast(nsstr("隐私密码已设置"), 2.0);
    if (pending == 3) privacyApplyMode(YES); // first enable
    else if (!privacyRestoreSettingsAfterAuth())
        showSettingsPanel();
}
static void helperPrivacyCancel(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    gPrivacyPending = 0;
    gPrivacyFaceFails = 0;
    if (gPrivacyField) MV(gPrivacyField, "resignFirstResponder");
    if (gPrivacyField2) MV(gPrivacyField2, "resignFirstResponder");
    hideMenu();
    if (!privacyRestoreSettingsAfterAuth())
        showSettingsPanel(); // switch back to the real state
}
static void helperLayoutTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if ((tag != 0 && tag != 1 && tag != 3 && tag != 4) || tag == gLayoutMode) return;
    // Per-scheme memory: save the current scheme's layout, then
    // restore the target scheme's remembered layout (screen
    // assignment, order, free slots incl. gaps) so switching
    // back days later returns the exact arrangement. Only a
    // scheme with no memory yet is generated by reflowing the
    // current visual order into the new column count. Legacy
    // slots: align to the old scheme first so the saved order
    // is the one on screen.
    ensureSlotsAlignedForLayoutMode();
    snapshotCurrentSchemeLayout();
    gSchemeSwitching = YES;
    gLayoutMode = tag;
    if (!restoreSchemeLayout(tag))
        compactSlotsForLayoutMode(tag);
    gSchemeSwitching = NO;
    gEditLoaded = YES;
    savePrefs(); // persist layout scheme
    saveOrder(); // persist mirror + every scheme's memory
    gGridBuilt = NO; // rebuild in new layout immediately
    refresh();
    showSettingsPanel(); // redraw selection state, panel stays on top
}
static void helperFolderSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gFolderLongMode = sender ? MB(sender, "isOn") : !gFolderLongMode;
    gEditLoaded = YES;
    savePrefs();
    if (gNewFolderBtn) {
        MVB(gNewFolderBtn, "setEnabled:", gFolderLongMode);
        MVD(gNewFolderBtn, "setAlpha:", gFolderLongMode ? 1.0 : 0.35);
    }
}
static void helperEditSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gEditMode = sender ? MB(sender, "isOn") : !gEditMode;
    gEditLoaded = YES;
    saveEditMode();
    if (!gEditMode && gJiggleMode) setJiggleMode(NO);
}
// ---- v11.3: long-press drag reorder across pages ----
// Switch relations: grid switch = show grid; edit switch (修改图标)
// alone gates long-press menu + jiggle + drag adjust (merged drag
// switch removed). Edit ON: long-press enters jiggle and the menu
// pops at the threshold; tapping 调节位置 in the menu (or moving)
// dismisses it and jiggle drag adjusts position, holding still
// keeps the menu. Edit OFF: no jiggle/drag (app may only drop into
// a folder; folder menu still follows the folder switch).
static CGPoint dragLocation(id recognizer, id view) {
    CGPoint pt = {0, 0};
    if (recognizer && view && responds(recognizer, "locationInView:"))
        pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
            recognizer, S("locationInView:"), view);
    return pt;
}
static void dragShiftOthers(void) {
    // Free positions: other cards never shift or compact upward.
    // Only grow each screen's scroll height a few rows past the
    // last occupied / target row so the card can be dropped lower.
    for (NSInteger pg = 0; pg < effectivePageCount(); pg++) {
        id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                      ? MAt(gPageViews, (NSUInteger)pg) : NULL;
        if (!page || !responds(page, "setContentSize:")) continue;
        BOOL isProv = gDragProvisional && pg == displayPageCount();
        NSInteger rows = isProv ? 0
            : pageMaxRow(realForDisplayPage(pg), gBuiltCols) + 1;
        if (pg == gDragTgtPage) {
            NSInteger tRow = gDragTgtSlot / 16 - 16;
            if (tRow + 1 > rows) rows = tRow + 1;
        }
        rows += 4;
        CGSize pcs;
        pcs.width = gBuiltWidth;
        pcs.height = pageContentHeight(rows, gBuiltCols, gBuiltCellH,
                                       topPadForPage(pg, gBuiltWidth,
                                                     gBuiltHeight),
                                       gBuiltWidth, gBuiltHeight);
        ((void (*)(id, SEL, CGSize))objc_msgSend)(
            page, S("setContentSize:"), pcs);
    }
}
static void dragCancelAutoScroll(void) {
    id nsObj = CLS("NSObject");
    if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("dragAutoScroll:"), NULL);
    if (gDragAutoLink) {
        MV(gDragAutoLink, "invalidate");
        MV(gDragAutoLink, "release");
        gDragAutoLink = NULL;
    }
    gDragAutoLastTs = 0;
    gDragAutoScheduled = NO;
    gDragAutoDirY = 0;
}
// Dragging an app over the CENTER of another card = folder
// candidate (edge = reorder, iOS-style). Dwelling ~0.55s arms it:
// drop then joins that folder, or creates a new folder with both.
static void dragHoverHighlight(NSInteger idx, CGFloat scale) {
    if (idx < 0 || !gCardViews || (NSUInteger)idx >= MCount(gCardViews)) return;
    id card = MAt(gCardViews, (NSUInteger)idx);
    if (!card || isKind(card, "NSNull") || !responds(card, "setTransform:"))
        return;
    LCScaleCtx ctx; ctx.view = card; ctx.scale = scale;
    ctx.alpha = 1; ctx.useAlpha = NO;
    if (nativeSpring(0.24, 0, 0.82, 0.2, scaleInvoke, &ctx)) return;
    AffineTransform_ tr = {scale, 0, 0, scale, 0, 0};
    ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
        card, S("setTransform:"), tr);
}
static void dragHoverClear(void) {
    id nsObj = CLS("NSObject");
    if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("dragHoverArm:"), NULL);
    if (gDragHoverIdx >= 0) dragHoverHighlight(gDragHoverIdx, 1.0);
    gDragHoverIdx = -1;
    gDragFolderTarget = -1;
    gDragHoverSince = 0;
}
static void helperDragHoverArm(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gDragging || gDragHoverIdx < 0) return;
    gDragFolderTarget = gDragHoverIdx;
    dragHoverHighlight(gDragHoverIdx, 1.10);
}
static void dragUpdateTarget(void) {
    if (!gOverlay || gDragIdx < 0) return;
    CGRect b = MRect(gOverlay, "bounds");
    CGFloat width = b.size.width, height = b.size.height;
    if (width <= 0 || gBuiltCols < 1) return;
    // target screen = the one currently shown (overlay scroll is
    // disabled during drag; only edge flips change it)
    NSInteger pg = gCurrentPage;
    if (pg < 0) pg = 0;
    if (pg > effectivePageCount() - 1) pg = effectivePageCount() - 1;
    id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                  ? MAt(gPageViews, (NSUInteger)pg) : NULL;
    CGFloat pageOffY = page ? MRect(page, "bounds").origin.y : 0;
    NSInteger col = (NSInteger)((gDragLast.x - gBuiltStartX) /
                                (gBuiltCellW + 12));
    if (gDragLast.x < gBuiltStartX) col = 0;
    if (col < 0) col = 0;
    if (col > gBuiltCols - 1) col = gBuiltCols - 1;
    // finger y in the screen's scroll-content coordinates; rows are
    // unbounded, dropping below the last row appends at the end
    CGFloat contentY = gDragLast.y + pageOffY; // v11.15 full-screen page
    CGFloat pageTopPad = topPadForPage(pg, gBuiltWidth, gBuiltHeight);
    // No top restriction: finger above the first row targets the
    // row above it (row -1, card at the very top of the page).
    CGFloat relY = contentY - pageTopPad;
    NSInteger row = (NSInteger)(relY / (gBuiltCellH + gBuiltRowGap));
    if (relY < 0 && relY != row * (gBuiltCellH + gBuiltRowGap)) row--;
    while (pageTopPad + row * (gBuiltCellH + gBuiltRowGap) < 0) row++;
    if (row > 500) row = 500;
    NSInteger pos = slotEncode(row, col);
    // Folder candidate: finger over another card's VISUAL frame.
    // The reorder preview shifts cards into other slots, so the
    // slot under the finger is not the card shown there; matching
    // by slot made drops land on the wrong card (or none).
    NSInteger hoverIdx = -1;
    id draggedItem = (gDragIdx >= 0 && (NSUInteger)gDragIdx < MCount(gFolders))
        ? MAt(gFolders, (NSUInteger)gDragIdx) : NULL;
    if (draggedItem && !isFolderToken(draggedItem) && gCardViews &&
        !(gDragProvisional && pg == displayPageCount())) {
        NSInteger realPg = realForDisplayPage(pg);
        NSInteger base = 0;
        for (NSInteger q = 0; q < realPg; q++) base += pageItemCount(q);
        for (NSInteger posInPage = 0; posInPage < pageItemCount(realPg);
             posInPage++) {
            NSInteger cand = base + posInPage;
            if (cand == gDragIdx || cand < 0 ||
                (NSUInteger)cand >= MCount(gFolders) ||
                (NSUInteger)cand >= MCount(gCardViews)) continue;
            id card = MAt(gCardViews, (NSUInteger)cand);
            if (!card || isKind(card, "NSNull")) continue;
            CGRect cell = MRect(card, "frame");
            BOOL candFolder = isFolderToken(MAt(gFolders, (NSUInteger)cand));
            // existing folder: almost whole card counts, easy drop;
            // plain app: center only, edges stay reorder
            CGFloat ix = cell.size.width * (candFolder ? 0.08 : 0.26);
            CGFloat iy = cell.size.height * (candFolder ? 0.06 : 0.24);
            if (gDragLast.x > cell.origin.x + ix &&
                gDragLast.x < cell.origin.x + cell.size.width - ix &&
                contentY > cell.origin.y + iy &&
                contentY < cell.origin.y + cell.size.height - iy) {
                hoverIdx = cand;
                break;
            }
        }
    }
    if (hoverIdx >= 0) {
        if (hoverIdx != gDragHoverIdx) {
            dragHoverClear();
            gDragHoverIdx = hoverIdx;
            BOOL tgtFolder = isFolderToken(MAt(gFolders, (NSUInteger)hoverIdx));
            // Timestamp dwell: a default-mode performSelector timer
            // can starve while the finger is down dragging (runloop
            // tracking), so the arm never fired before release and
            // the drop never joined the folder. The timestamp is
            // checked on Changed and again at dragEnd; the timer
            // (common modes) only drives the visual arm.
            gDragHoverSince = nowSeconds();
            gDragHoverDwell = tgtFolder ? 0.20 : 0.40;
            dragHoverHighlight(hoverIdx, tgtFolder ? 1.08 : 1.05);
            if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:inModes:")) {
                id modes = M(CLS("NSMutableArray"), "array");
                if (modes) {
                    MV1(modes, "addObject:", nsstr("kCFRunLoopCommonModes"));
                    MV1(modes, "addObject:", nsstr("kCFRunLoopDefaultMode"));
                    ((void (*)(id, SEL, SEL, id, double, id))objc_msgSend)(
                        gHelper, S("performSelector:withObject:afterDelay:inModes:"),
                        S("dragHoverArm:"), NULL, gDragHoverDwell, modes);
                }
            } else if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
                ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                    gHelper, S("performSelector:withObject:afterDelay:"),
                    S("dragHoverArm:"), NULL, gDragHoverDwell);
        } else if (gDragFolderTarget < 0 && gDragHoverSince > 0 &&
                   nowSeconds() - gDragHoverSince >= gDragHoverDwell) {
            gDragFolderTarget = hoverIdx;
            dragHoverHighlight(hoverIdx, 1.10);
        }
        // Freeze the preview as-is while hovering: resetting it
        // moved the target card out from under the finger and the
        // hover (and its dwell) kept cancelling itself.
    } else {
        if (gDragHoverIdx >= 0) dragHoverClear();
        if (!gDragFolderOnly && (pg != gDragTgtPage || pos != gDragTgtSlot)) {
            gDragTgtPage = pg;
            gDragTgtSlot = pos;
            dragShiftOthers();
        }
    }
    // left/right edge dwell -> flip screen after ~0.6s; dwelling at
    // the right edge of the LAST screen creates a provisional new
    // sub-screen to drop into (kept only if dropped there)
    NSInteger dir = 0;
    if (gDragLast.x < 44 && pg > 0) dir = -1;
    else if (gDragLast.x > width - 44 &&
             (pg < displayPageCount() - 1 ||
              // last display screen is the last normal screen
              // (privacy is first): dwell creates a provisional
              // new sub-screen appended after it
              (!gDragProvisional && pg == displayPageCount() - 1)))
        dir = 1;
    id nsObj = CLS("NSObject");
    if (dir != gDragEdgeDir) {
        if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
            ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
                nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
                gHelper, S("dragEdgeFlip:"), NULL);
        gDragEdgeDir = dir;
        if (dir != 0 && gHelper &&
            responds(gHelper, "performSelector:withObject:afterDelay:inModes:")) {
            // Common modes: default-mode timers starve while the
            // finger is down dragging (tracking runloop).
            id modes = M(CLS("NSMutableArray"), "array");
            if (modes) MV1(modes, "addObject:", nsstr("kCFRunLoopCommonModes"));
            ((void (*)(id, SEL, SEL, id, double, id))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:inModes:"),
                S("dragEdgeFlip:"), NULL, 0.45, modes);
        }
    }
    // top/bottom edge -> auto-scroll this screen vertically so a
    // long screen can be reordered beyond the visible rows
    NSInteger dirY = 0;
    CGFloat maxOffY = 0;
    if (page && responds(page, "contentSize")) {
        CGSize cs = ((CGSize (*)(id, SEL))objc_msgSend)(page, S("contentSize"));
        maxOffY = cs.height - MRect(page, "frame").size.height;
        if (maxOffY < 0) maxOffY = 0;
    }
    if (gDragLast.y < gHeaderHeight + 36 && pageOffY > 0) dirY = -1;
    else if (gDragLast.y > height - gBottomArea - 36 && pageOffY < maxOffY) dirY = 1;
    if (dirY == 0) {
        if (gDragAutoDirY != 0) dragCancelAutoScroll();
    } else {
        gDragAutoDirY = dirY;
        if (!gDragAutoScheduled && gHelper) {
            // Per-frame display-link stepping (80-120Hz) instead
            // of 12pt jumps every 80ms; timer only as fallback.
            gDragAutoLink = makeAutoScrollLink(gHelper, "dragAutoScroll:");
            if (gDragAutoLink) {
                gDragAutoScheduled = YES;
                gDragAutoLastTs = 0;
            } else if (responds(gHelper,
                       "performSelector:withObject:afterDelay:")) {
                gDragAutoScheduled = YES;
                ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                    gHelper, S("performSelector:withObject:afterDelay:"),
                    S("dragAutoScroll:"), NULL, 0.08);
            }
        }
    }
}
static void helperDragAutoScroll(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    // arg is the CADisplayLink in link mode, NULL for the timer
    // fallback. Link mode stays scheduled until dragCancel.
    if (!gDragAutoLink) gDragAutoScheduled = NO;
    if (!gDragging || gDragAutoDirY == 0 || !gOverlay) {
        if (gDragAutoLink) dragCancelAutoScroll();
        return;
    }
    NSInteger pg = gCurrentPage;
    if (pg < 0) pg = 0;
    if (pg > effectivePageCount() - 1) pg = effectivePageCount() - 1;
    id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                  ? MAt(gPageViews, (NSUInteger)pg) : NULL;
    if (!page || !responds(page, "setContentOffset:")) return;
    // ~170pt/s continuous, frame-rate independent.
    CGFloat oy = MRect(page, "bounds").origin.y +
        gDragAutoDirY * 170 * autoScrollDelta(arg, &gDragAutoLastTs);
    CGFloat maxOy = 0;
    if (responds(page, "contentSize")) {
        CGSize cs = ((CGSize (*)(id, SEL))objc_msgSend)(page, S("contentSize"));
        maxOy = cs.height - MRect(page, "frame").size.height;
        if (maxOy < 0) maxOy = 0;
    }
    if (oy < 0) oy = 0;
    if (oy > maxOy) oy = maxOy;
    CGPoint off; off.x = 0; off.y = oy;
    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
        page, S("setContentOffset:"), off);
    dragUpdateTarget(); // re-target + reschedule while at the edge
}
static void helperDragEdgeFlip(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gDragging || gDragEdgeDir == 0 || !gOverlay) return;
    CGRect b = MRect(gOverlay, "bounds");
    CGFloat width = b.size.width, height = b.size.height;
    if (width <= 0) return;
    NSInteger curPage = gCurrentPage;
    if (curPage < 0) curPage = 0;
    if (curPage > effectivePageCount() - 1)
        curPage = effectivePageCount() - 1;
    NSInteger next = curPage + gDragEdgeDir;
    if (next < 0) { gDragEdgeDir = 0; return; }
    BOOL wantProvisional = !gDragProvisional && gDragEdgeDir > 0 &&
        curPage == displayPageCount() - 1;
    if (wantProvisional) {
        // Provisional new sub-screen appended at the display end
        // (privacy screen is first, so nothing shifts).
        next = displayPageCount();
        gDragProvisional = YES;
        id pv = makePageView(next, width, height, height + 1);
        if (!pv) { gDragProvisional = NO; gDragEdgeDir = 0; return; }
        MVB(pv, "setScrollEnabled:", NO); // still dragging
        if (responds(gOverlay, "setContentSize:")) {
            CGSize cs;
            cs.width = width * effectivePageCount(); cs.height = height;
            ((void (*)(id, SEL, CGSize))objc_msgSend)(
                gOverlay, S("setContentSize:"), cs);
        }
    } else if (next >= effectivePageCount()) {
        gDragEdgeDir = 0; return;
    }
    CGPoint off; off.x = next * width; off.y = 0;
    if (responds(gOverlay, "setContentOffset:animated:"))
        ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
            gOverlay, S("setContentOffset:animated:"), off, YES);
    gCurrentPage = next;
    gDragEdgeDir = 0; // re-arm if finger still at edge
    dragUpdateTarget();
}
static void dragEnd(BOOL cancelled) {
    id nsObj = CLS("NSObject");
    if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("dragEdgeFlip:"), NULL);
    gDragEdgeDir = 0;
    dragCancelAutoScroll();
    if (gDragSnapshot) {
        MV(gDragSnapshot, "removeFromSuperview");
        MV(gDragSnapshot, "release");
        gDragSnapshot = NULL;
    }
    if (gOverlay) MVB(gOverlay, "setScrollEnabled:", YES);
    for (NSUInteger i = 0; i < MCount(gPageViews); i++)
        MVB(MAt(gPageViews, i), "setScrollEnabled:", YES);
    BOOL moved = gDragMoved && !cancelled;
    NSInteger folderTarget = (!cancelled && gDragMoved)
        ? gDragFolderTarget : -1;
    if (folderTarget < 0 && moved && gDragHoverIdx >= 0 &&
        gDragHoverIdx != gDragIdx &&
        (NSUInteger)gDragHoverIdx < MCount(gFolders)) {
        // Release-time verdict, independent of the dwell timer:
        // releasing over an existing folder always joins it;
        // releasing over a plain app creates a folder only if
        // the finger dwelled there long enough (timestamp).
        BOOL tgtFolder = isFolderToken(MAt(gFolders, (NSUInteger)gDragHoverIdx));
        if (tgtFolder || (gFolderLongMode && gDragHoverSince > 0 &&
            nowSeconds() - gDragHoverSince >= gDragHoverDwell))
            folderTarget = gDragHoverIdx;
    }
    // Folder-settings switch off: no folder control at all --
    // dropping must neither create a folder nor join an existing
    // one; fall through to plain reorder instead.
    if (!gFolderLongMode) folderTarget = -1;
    dragHoverClear();
    NSInteger from = gDragIdx;
    NSInteger srcPg = gDragSrcPage;
    NSInteger tgtPg = gDragTgtPage;
    NSInteger srcSlot = gDragSrcSlot, tgtSlot = gDragTgtSlot;
    gDragSlotsReady = NO;
    BOOL provisional = gDragProvisional;
    gDragging = NO; gDragMoved = NO; gDragFolderOnly = NO;
    gDragIdx = -1;
    gDragProvisional = NO;
    gSuppressTapUntil = nowSeconds() + 0.35;
    if (cancelled && gLongMenuShown) { hideMenu(); gLongMenuShown = NO; }
    if (moved && from >= 0 && folderTarget >= 0 && folderTarget != from &&
        (NSUInteger)from < MCount(gFolders) &&
        (NSUInteger)folderTarget < MCount(gFolders) &&
        !isFolderToken(MAt(gFolders, (NSUInteger)from))) {
        // drop on a card center after dwell: join / create folder
        id draggedApp = retain(MAt(gFolders, (NSUInteger)from));
        id targetItem = retain(MAt(gFolders, (NSUInteger)folderTarget));
        id def = folderDefByToken(targetItem);
        if (def) {
            id apps = folderApps(def);
            if (apps && !arrContains(apps, draggedApp))
                MV1(apps, "addObject:", draggedApp);
            saveFolderDefs();
            // dragged app leaves the grid arrays + its page
            removeGridItemAtIndex(from);
            NSInteger srcReal = realForDisplayPage(srcPg);
            id srcPage = (srcReal < (NSInteger)MCount(gPages))
                ? MAt(gPages, (NSUInteger)srcReal) : NULL;
            if (srcPage && responds(srcPage, "removeObject:"))
                MV1(srcPage, "removeObject:", draggedApp);
            updateFolderItemData(def);
            removeSlot(draggedApp); // its slot stays empty
            saveOrder();
        } else {
            // create a folder holding target + dragged, at target slot
            id apps = M(CLS("NSMutableArray"), "array");
            MV1(apps, "addObject:", targetItem);
            MV1(apps, "addObject:", draggedApp);
            def = createFolderDef(NULL, apps);
            saveFolderDefs();
            id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
            // replace target item with the folder token in place
            if (responds(gFolders, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gFolders,
                    S("replaceObjectAtIndex:withObject:"),
                    (NSUInteger)folderTarget, token);
            if (responds(gNames, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gNames,
                    S("replaceObjectAtIndex:withObject:"),
                    (NSUInteger)folderTarget,
                    M1(def, "objectForKey:", nsstr("name")));
            if (responds(gVersions, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gVersions,
                    S("replaceObjectAtIndex:withObject:"),
                    (NSUInteger)folderTarget, folderCountText(2));
            if (responds(gIcons, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gIcons,
                    S("replaceObjectAtIndex:withObject:"),
                    (NSUInteger)folderTarget, M(CLS("NSNull"), "null"));
            if (responds(gCustomIcons, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(gCustomIcons,
                    S("replaceObjectAtIndex:withObject:"),
                    (NSUInteger)folderTarget, M(CLS("NSNull"), "null"));
            // pages: target entry becomes token, dragged entry removed
            for (NSUInteger q = 0; q < MCount(gPages); q++) {
                id page = MAt(gPages, q);
                for (NSUInteger j = 0; j < MCount(page); j++) {
                    id e = MAt(page, j);
                    if (e && responds(e, "isEqual:") &&
                        ((BOOL (*)(id, SEL, id))objc_msgSend)(
                            e, S("isEqual:"), targetItem) &&
                        responds(page, "replaceObjectAtIndex:withObject:"))
                        ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(page,
                            S("replaceObjectAtIndex:withObject:"), j, token);
                }
                if (responds(page, "removeObject:"))
                    MV1(page, "removeObject:", draggedApp);
            }
            // folder token inherits the target card's free slot
            NSInteger fr, fc;
            if (explicitSlot(targetItem, &fr, &fc)) setSlot(token, fr, fc);
            removeSlot(targetItem);
            removeSlot(draggedApp);
            removeGridItemAtIndex(from);
            reorderArraysToPages();
            saveOrder();
        }
        if (draggedApp) MV(draggedApp, "release");
        if (targetItem) MV(targetItem, "release");
        cleanupEmptyNormalPages();
        gDataVersion++;
        gGridBuilt = NO;
        if (!gCancelNoRefresh) { refresh(); flushDeferredScanDone(); }
        return;
    }
    if (moved && from >= 0 && gPages && !gDragFolderOnly &&
        (tgtPg != srcPg || tgtSlot != srcSlot)) {
        id folder = retain(MAt(gFolders, (NSUInteger)from));
        BOOL onProvisional = provisional && tgtPg == displayPageCount();
        if (onProvisional) {
            // Drop on the provisional screen: it becomes a real
            // sub-screen (real order: before the privacy screen,
            // display order: appended at the end).
            id newPage = M(CLS("NSMutableArray"), "array");
            if (newPage && responds(gPages, "insertObject:atIndex:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    gPages, S("insertObject:atIndex:"), newPage,
                    (NSUInteger)privacyPageIndex());
        }
        NSInteger tgtReal = onProvisional ? normalPageCount() - 1
                                          : realForDisplayPage(tgtPg);
        NSInteger srcReal = realForDisplayPage(srcPg);
        // Occupant of the target slot (if any) swaps into the
        // dragged card's old slot/page; empty slot = gap remains.
        id occupant = NULL;
        if (tgtReal < (NSInteger)MCount(gPages)) {
            id slots = pageSlots(tgtReal, gBuiltCols);
            id tpage = MAt(gPages, (NSUInteger)tgtReal);
            for (NSInteger j = 0; j < pageItemCount(tgtReal) &&
                 j < (NSInteger)MCount(slots); j++) {
                NSInteger enc = ((NSInteger (*)(id, SEL))objc_msgSend)(
                    MAt(slots, (NSUInteger)j), S("integerValue"));
                id cand = MAt(tpage, (NSUInteger)j);
                if (enc == tgtSlot && cand &&
                    !(responds(cand, "isEqual:") &&
                      ((BOOL (*)(id, SEL, id))objc_msgSend)(
                          cand, S("isEqual:"), folder))) {
                    occupant = retain(cand);
                    break;
                }
            }
        }
        id srcPage = (srcReal < (NSInteger)MCount(gPages))
                         ? MAt(gPages, (NSUInteger)srcReal) : NULL;
        id tgtPage = (tgtReal < (NSInteger)MCount(gPages))
                         ? MAt(gPages, (NSUInteger)tgtReal) : NULL;
        if (srcPage && responds(srcPage, "removeObject:"))
            MV1(srcPage, "removeObject:", folder);
        if (occupant && tgtPage && responds(tgtPage, "removeObject:"))
            MV1(tgtPage, "removeObject:", occupant);
        if (tgtPage && folder && !arrContains(tgtPage, folder))
            MV1(tgtPage, "addObject:", folder);
        if (occupant && srcPage && !arrContains(srcPage, occupant))
            MV1(srcPage, "addObject:", occupant);
        setSlot(folder, tgtSlot / 16 - 16, tgtSlot % 16);
        if (occupant)
            setSlot(occupant, srcSlot / 16 - 16, srcSlot % 16);
        if (occupant) MV(occupant, "release");
        NSInteger landPage = tgtPg; // display page landed on
        for (NSInteger i = normalPageCount() - 1; i >= 1; i--) {
            if (pageItemCount(i) == 0 &&
                responds(gPages, "removeObjectAtIndex:")) {
                NSInteger disp = displayForRealPage(i);
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                    gPages, S("removeObjectAtIndex:"), (NSUInteger)i);
                if (disp < landPage) landPage--;
            }
        }
        if (landPage < 0) landPage = 0;
        if (landPage > displayPageCount() - 1)
            landPage = displayPageCount() - 1;
        gCurrentPage = landPage;
        reorderArraysToPages();
        if (folder) MV(folder, "release");
        saveOrder(); // __order__ + __pages__ + __slots__
        gDataVersion++;
    } else if (provisional && gCurrentPage > displayPageCount() - 1) {
        gCurrentPage = displayPageCount() - 1; // provisional gone
    }
    cleanupEmptyNormalPages();
    if (!moved && !cancelled && gLongMenuShown) {
        // Menu already popped at the threshold and the finger held
        // still: keep it open for the tap choice, restore the card,
        // and skip the rebuild that would churn views under it.
        if (from >= 0 && gCardViews && (NSUInteger)from < MCount(gCardViews)) {
            id c = MAt(gCardViews, (NSUInteger)from);
            if (c && !isKind(c, "NSNull")) MVD(c, "setAlpha:", 1);
        }
        if (gMenuView) MVB(gMenuView, "setUserInteractionEnabled:", YES);
        gLongMenuShown = NO;
        return;
    }
    gGridBuilt = NO;
    if (gCancelNoRefresh) return; // transient cancel: no host writes
    refresh(); // rebuild at final positions (also restores on cancel)
    flushDeferredScanDone();
    if (gJiggleMode) setJiggleMode(YES); // stay jiggling, drag next card at once
}
static void helperCardLongPressed(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    // Multi-touch: a second finger long-pressing another card must
    // not hijack the in-flight drag (snapshot leak + alpha residue).
    if (gDragging && gDragRecognizer && recognizer != gDragRecognizer)
        return;
    id view = M(recognizer, "view");
    if (!view || !responds(view, "tag")) return;
    id host = gOverlay ? M(gOverlay, "superview") : NULL;
    if (!host) host = topView();
    if (!host) return;
    CGPoint pt = dragLocation(recognizer, host);
    if (state == 1) { // Began
        NSInteger begIdx = responds(view, "tag")
            ? ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag")) : -1;
        BOOL begFolder = begIdx >= 0 && (NSUInteger)begIdx < MCount(gFolders) &&
            isFolderToken(MAt(gFolders, (NSUInteger)begIdx));
        // Last-resort stale-duration guard: outside jiggle the
        // long-press must be 0.9s. A recognizer still at the 0.05s
        // jiggle duration would turn a plain tap (e.g. on a folder)
        // into jiggle entry; reset it and ignore this Began instead.
        if (!gJiggleMode && responds(recognizer, "minimumPressDuration") &&
            ((double (*)(id, SEL))objc_msgSend)(
                recognizer, S("minimumPressDuration")) < 0.5) {
            MVD(recognizer, "setMinimumPressDuration:", 0.9);
            animatePress(M(view, "superview"), NO);
            return;
        }
        animatePress(M(view, "superview"), NO);
        NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag"));
        if (idx < 0 || (NSUInteger)idx >= MCount(gFolders)) return;
        gSelected = idx;
        gDragStart = pt; gDragLast = pt;
        gDragMoved = NO;
        gLongMenuShown = NO;
        if (!gEditMode && begFolder) {
            // Folder card, edit switch off: long-press menu
            // (rename/delete) pops at the threshold, unless the
            // folder long-press switch is off (then nothing, and
            // the release must not open the folder either).
            gSuppressTapUntil = nowSeconds() + 0.35;
            if (gFolderLongMode) {
                showPanel(5);
                gLongMenuShown = gMenuView && !MB(gMenuView, "isHidden");
            }
            return;
        }
        gDragging = YES;
        gDragRecognizer = recognizer;
        BOOL wasJiggle = gJiggleMode;
        // Jiggle / free-position adjust only with the icon-edit
        // switch on (drag switch merged into it).
        if (gEditMode && !gJiggleMode) setJiggleMode(YES);
        (void)wasJiggle;
        // Edit switch off + plain app: drag may only drop into a
        // folder (no reorder/jiggle), so folders stay usable while
        // the anti-mistouch edit switch is off.
        gDragFolderOnly = !gEditMode && !begFolder;
        gDragIdx = idx;
        gDragProvisional = NO;
        dragCancelAutoScroll();
        NSInteger srcRealPg = 0;
        if (!pagePosForIndex(idx, &srcRealPg, &gDragSrcPos)) {
            srcRealPg = 0; gDragSrcPos = idx;
        }
        gDragSrcPage = displayForRealPage(srcRealPg);
        gDragTgtPage = gDragSrcPage;
        gDragSlotsReady = NO;
        {
            id slots = pageSlots(srcRealPg, gBuiltCols);
            gDragSrcSlot = (slots && gDragSrcPos < (NSInteger)MCount(slots))
                ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                      MAt(slots, (NSUInteger)gDragSrcPos),
                      S("integerValue"))
                : slotEncode(0, 0);
            gDragTgtSlot = gDragSrcSlot;
        }
        // The pressed button's own superview IS the card container:
        // trust it over any index lookup so the drag snapshot can
        // never be a different icon than the one under the finger.
        id container = M(view, "superview");
        if (!container || isKind(container, "NSNull"))
            container = (gCardViews && (NSUInteger)idx < MCount(gCardViews))
                           ? MAt(gCardViews, (NSUInteger)idx) : NULL;
        if (!container || isKind(container, "NSNull")) {
            gDragging = NO;
            if (begFolder ? gFolderLongMode : gEditMode) {
                gSuppressTapUntil = nowSeconds() + 0.35;
                showPanel(begFolder ? 5 : 0);
                gLongMenuShown = gMenuView && !MB(gMenuView, "isHidden");
            }
            return;
        }
        CGRect cf = MRect(container, "frame");
        CGRect ob = MRect(gOverlay, "bounds");
        CGFloat pageX = gDragSrcPage * ob.size.width;
        // card y is in its screen's scroll content; subtract that
        // screen's vertical offset for the on-screen snapshot frame
        id srcPageView = (gPageViews &&
                          gDragSrcPage < (NSInteger)MCount(gPageViews))
                             ? MAt(gPageViews, (NSUInteger)gDragSrcPage)
                             : NULL;
        CGFloat pageOffY = srcPageView
            ? MRect(srcPageView, "bounds").origin.y : 0;
        CGRect screen = rectMake(pageX - ob.origin.x + cf.origin.x,
                                 cf.origin.y - pageOffY,
                                 cf.size.width, cf.size.height);
        gDragOffset.x = pt.x - (screen.origin.x + screen.size.width / 2);
        gDragOffset.y = pt.y - (screen.origin.y + screen.size.height / 2);
        id snap = NULL;
        if (responds(container, "snapshotViewAfterScreenUpdates:"))
            snap = ((id (*)(id, SEL, BOOL))objc_msgSend)(
                container, S("snapshotViewAfterScreenUpdates:"), NO);
        if (snap) {
            gDragSnapshot = retain(snap);
            MVRect(snap, "setFrame:", screen);
            // Pickup spring (home-screen lift): scale/alpha ease
            // in instead of snapping to the lifted state.
            LCScaleCtx sctx; sctx.view = snap; sctx.scale = 1.08;
            sctx.alpha = 0.92; sctx.useAlpha = YES;
            if (!nativeSpring(0.24, 0, 0.82, 0.2, scaleInvoke, &sctx)) {
                struct { CGFloat a, b, c, d, tx, ty; } tr = {1.08, 0, 0, 1.08, 0, 0};
                if (responds(snap, "setTransform:"))
                    ((void (*)(id, SEL, typeof(tr)))objc_msgSend)(
                        snap, S("setTransform:"), tr);
                MVD(snap, "setAlpha:", 0.92);
            }
            id layer = M(snap, "layer");
            if (layer) {
                if (responds(layer, "setShadowOpacity:"))
                    ((void (*)(id, SEL, float))objc_msgSend)(
                        layer, S("setShadowOpacity:"), 0.35f);
                MVD(layer, "setShadowRadius:", 12);
                CGSize so; so.width = 0; so.height = 6;
                if (responds(layer, "setShadowOffset:"))
                    ((void (*)(id, SEL, CGSize))objc_msgSend)(
                        layer, S("setShadowOffset:"), so);
            }
            MV1(host, "addSubview:", snap);
            MV1(host, "bringSubviewToFront:", snap);
        }
        MVD(container, "setAlpha:", 0.15);
        if (gOverlay) MVB(gOverlay, "setScrollEnabled:", NO);
        for (NSUInteger i = 0; i < MCount(gPageViews); i++)
            MVB(MAt(gPageViews, i), "setScrollEnabled:", NO);
        // Edit switch on: edit/folder menu pops at the threshold
        // right away; dragging then dismisses it (Changed) and the
        // drag takes over, holding still keeps it for the choice.
        if (!wasJiggle && (begFolder ? gFolderLongMode : gEditMode)) {
            gSuppressTapUntil = nowSeconds() + 0.35;
            showPanel(begFolder ? 5 : 0);
            gLongMenuShown = gMenuView && !MB(gMenuView, "isHidden");
            // The full-screen menu must not intercept/cancel the
            // in-flight drag touch; re-enabled when the menu is
            // kept open after a still release (dragEnd/hideMenu).
            if (gMenuView) MVB(gMenuView, "setUserInteractionEnabled:", NO);
        }
    } else if (state == 2) { // Changed
        if (!gDragging) return;
        gDragLast = pt;
        CGFloat dx = pt.x - gDragStart.x, dy = pt.y - gDragStart.y;
        if (dx * dx + dy * dy > 144) {
            gDragMoved = YES;
            if (gLongMenuShown) {
                hideMenu(); gLongMenuShown = NO;
                if (gDragSnapshot)
                    MV1(host, "bringSubviewToFront:", gDragSnapshot);
            }
        }
        if (gDragSnapshot) {
            CGRect f = MRect(gDragSnapshot, "frame");
            // frame is in transformed coords; move via center instead
            CGPoint center;
            center.x = pt.x - gDragOffset.x;
            center.y = pt.y - gDragOffset.y;
            (void)f;
            if (responds(gDragSnapshot, "setCenter:"))
                ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                    gDragSnapshot, S("setCenter:"), center);
        }
        if (gDragMoved && !gDragFolderOnly && !gDragSlotsReady) {
            materializeSlots(gBuiltCols);
            gDragSlotsReady = YES;
            dragShiftOthers(); // extra rows below for free drop
        }
        if (gDragMoved) dragUpdateTarget();
    } else if (state == 3) { // Ended
        if (gDragging) {
            BOOL wasMoved = gDragMoved;
            BOOL menuWasShown = gLongMenuShown;
            NSInteger idx = gDragIdx;
            // In jiggle the 0.05s long-press pre-empts the button
            // tap (cancelsTouchesInView), so a tap never reached
            // appTapped:. Capture the token and treat a still
            // release in jiggle as the tap: a folder pops its
            // rename/delete menu (never opens in jiggle), a plain
            // app pops its edit menu so the user can
            // uninstall/rename app after app without leaving
            // jiggle (menu actions never exit jiggle themselves,
            // and nothing auto-pops after executing: the next tap
            // pops the menu again). A moved release is a
            // drag/sort and must pop nothing.
            BOOL jiggleTapFolder = gJiggleMode && !wasMoved && idx >= 0 &&
                (NSUInteger)idx < MCount(gFolders) &&
                isFolderToken(MAt(gFolders, (NSUInteger)idx));
            id jiggleTapToken = (gJiggleMode && !wasMoved && idx >= 0 &&
                (NSUInteger)idx < MCount(gFolders))
                ? retain(MAt(gFolders, (NSUInteger)idx)) : NULL;
            dragEnd(NO); // keeps the threshold menu open if held still
            if (jiggleTapToken && jiggleTapFolder) {
                // Folder menu only (rename / delete / cancel); if
                // the threshold menu is already open (first entry
                // by long-press) dragEnd kept it, so pop nothing.
                if (!menuWasShown) {
                    for (NSUInteger i = 0; i < MCount(gFolders); i++) {
                        id e = MAt(gFolders, i);
                        if (e && responds(e, "isEqual:") &&
                            ((BOOL (*)(id, SEL, id))objc_msgSend)(
                                e, S("isEqual:"), jiggleTapToken)) {
                            gSelected = (NSInteger)i;
                            showPanel(5); // folder menu, jiggle stays
                            break;
                        }
                    }
                }
            } else if (jiggleTapToken && gJiggleMode && gEditMode &&
                       !menuWasShown) {
                // Re-find by token: dragEnd rebuilt the grid, so a
                // bare index could in principle have shifted.
                for (NSUInteger i = 0; i < MCount(gFolders); i++) {
                    id e = MAt(gFolders, i);
                    if (e && responds(e, "isEqual:") &&
                        ((BOOL (*)(id, SEL, id))objc_msgSend)(
                            e, S("isEqual:"), jiggleTapToken)) {
                        gSelected = (NSInteger)i;
                        showPanel(0); // edit menu, jiggle stays on
                        break;
                    }
                }
            }
            if (jiggleTapToken) MV(jiggleTapToken, "release");
            if (!jiggleTapToken && !gJiggleMode && !wasMoved &&
                !menuWasShown && idx >= 0 &&
                (NSUInteger)idx < MCount(gFolders)) {
                // Fallback only if the threshold menu did not show.
                if (isFolderToken(MAt(gFolders, (NSUInteger)idx))) {
                    if (!gFolderLongMode) return;
                    gSelected = idx;
                    showPanel(5); // folder menu
                } else if (gEditMode) {
                    gSelected = idx;
                    showPanel(0); // edit menu
                }
            }
        } else if (!gEditMode) {
            // Menu already popped at the threshold; release just
            // leaves it open for the tap choice.
            if (gLongMenuShown) {
                gLongMenuShown = NO;
                gSuppressTapUntil = nowSeconds() + 0.35;
                return;
            }
            NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag"));
            if (idx < 0 || (NSUInteger)idx >= MCount(gFolders)) return;
            BOOL isFolder = isFolderToken(MAt(gFolders, (NSUInteger)idx));
            if (isFolder ? !gFolderLongMode : !gEditMode) return;
            gSelected = idx;
            gSuppressTapUntil = nowSeconds() + 0.35;
            showPanel(isFolder ? 5 : 0);
        }
    } else if (state == 4 || state == 5) { // Cancelled / Failed
        if (gDragging) dragEnd(YES);
        else if (gLongMenuShown) { hideMenu(); gLongMenuShown = NO; }
    }
}
static BOOL appsCountChanged(void) {
    id entries = dirEntries(appsDirPath());
    NSUInteger n = 0;
    for (NSUInteger i = 0; i < MCount(entries); i++)
        if (hasSuffix(MAt(entries, i), ".app")) n++;
    return (NSInteger)n != (gKnownAppCount >= 0 ? gKnownAppCount
                                                : (NSInteger)MCount(gFolders));
}
static void helperSettingsTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gEnabled && !gAddFlowHidden) {
        rescanAppsOnEntry(); refresh();
    }
    showSettingsPanel();
}
static void helperSettingsClose(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    // Explicit close wins over any pending auth restore retry.
    gPrivacySettingsHiddenForAuth = NO;
    gPrivacyRestoreTries = 0;
    cancelDelayed("privacyRestoreRetry:");
    privacyDisarmRestoreWindow(); // explicit close wins
    hideSettings();
    if (gAddFlowHidden) { // manual return from add flow
        finishAddFlow();
    }
}
static void helperGridSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gEnabled = sender ? MB(sender, "isOn") : !gEnabled;
    if (gEnabled) gEntryResetScroll = YES; // reopening keeps current page
    gAddFlowHidden = NO;
    gAddFlowSeenPresented = NO;
    gAddFlowQuietChecks = 0;
    savePrefs(); // persist grid mode, auto-restore next entry
    if (gEnabled) {
        // Enabling with no data yet: cached list paints complete
        // at once, calibration rescan only on real change.
        if (!gFolders && loadScanCache()) rescanAppsOnEntry();
        else rescanApps();
    }
    refresh();
    // keep panel on top after refresh reorders views
    id view = hostView();
    if (view && gSettingsView && !MB(gSettingsView, "isHidden")) {
        if (M(gSettingsView, "superview") != view) {
            MV(gSettingsView, "removeFromSuperview");
            MV1(view, "addSubview:", gSettingsView);
        }
        MV1(view, "bringSubviewToFront:", gSettingsView);
    }
}
static void postWallOnChanged(BOOL cleared) {
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (!center || !responds(center, "postNotificationName:object:userInfo:"))
        return;
    id info = M(CLS("NSMutableDictionary"), "dictionary");
    id numCls = CLS("NSNumber");
    if (info && numCls && responds(numCls, "numberWithBool:")) {
        ((void (*)(id, SEL, id, id))objc_msgSend)(info,
            S("setObject:forKey:"),
            ((id (*)(id, SEL, BOOL))objc_msgSend)(
                numCls, S("numberWithBool:"), gWallOn),
            nsstr("on"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(info,
            S("setObject:forKey:"),
            ((id (*)(id, SEL, BOOL))objc_msgSend)(
                numCls, S("numberWithBool:"), cleared),
            nsstr("cleared"));
        // Source marker: our own wallOnChanged: observer must not
        // re-handle (and re-save/re-refresh) our own broadcast.
        // The source page only reads on/cleared, so this is inert
        // for it.
        ((void (*)(id, SEL, id, id))objc_msgSend)(info,
            S("setObject:forKey:"), nsstr("app"), nsstr("from"));
    }
    ((void (*)(id, SEL, id, id, id))objc_msgSend)(center,
        S("postNotificationName:object:userInfo:"),
        nsstr("LCWallpaperOnChanged"), NULL, info);
}
// Wallpaper row choices: tag 2 change (turns on), 3 clear (turns off).
static void helperWallModeTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if (tag == 3) { // clear: delete file + average, turn off
        id fm = M(CLS("NSFileManager"), "defaultManager");
        if (fm && responds(fm, "removeItemAtPath:error:"))
            ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(
                fm, S("removeItemAtPath:error:"), wallpaperPath(), NULL);
        clearWallAvg();
        invalidateWallpaper();
        gWallOn = NO;
        savePrefs();
        postWallOnChanged(YES);
        gGridBuilt = NO;
        refresh();
        showSettingsPanel();
        return;
    }
    if (tag == 2) {
        privacyDisarmRestoreWindow(); // explicit user action
        hideSettings();
        gPickMode = 1;
        presentPicker(); // picker done turns wallpaper on
    }
}
// Wallpaper changed elsewhere: follow without reposting. Our own
// broadcast carries from=app and is ignored (the clear path used
// to echo back into a second savePrefs + refresh here).
static void helperWallOnChanged(id self, SEL cmd, id note) {
    (void)self; (void)cmd;
    id info = note ? M(note, "userInfo") : NULL;
    id from = info ? M1(info, "objectForKey:", nsstr("from")) : NULL;
    if (from && responds(from, "isEqualToString:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(
            from, S("isEqualToString:"), nsstr("app")))
        return;
    id on = info ? M1(info, "objectForKey:", nsstr("on")) : NULL;
    if (!on || !responds(on, "boolValue")) return;
    BOOL v = MB(on, "boolValue");
    id cl = M1(info, "objectForKey:", nsstr("cleared"));
    BOOL cleared = cl && responds(cl, "boolValue") && MB(cl, "boolValue");
    if (cleared) { clearWallAvg(); invalidateWallpaper(); }
    if (v == gWallOn && !cleared) return;
    gWallOn = v;
    savePrefs();
    gGridBuilt = NO;
    refresh();
}
// ---- edit menu: uninstall / reset data (same edit switch as
// rename/icon; menu only reachable with the switch on) ----
// Reset data = clear the app's data container(s) back to the
// just-installed state, app bundle kept (upstream LCContainerView
// deleteData: remove container contents except LCContainerInfo.plist,
// plus keychain cleanup). Uninstall = delete the .app folder and
// its data container(s) (upstream uninstall + delete-data).
// Containers still referenced by another app copy are skipped so a
// shared container is never wiped from under the other copy.
static BOOL gEditActionBusy = NO;
static NSInteger gEditAction = 0; // 1 uninstall, 2 reset data
static id gEditFolder = NULL, gEditName = NULL; // retained snapshot
static NSInteger gEditFail = 0, gEditSkipped = 0, gEditFound = 0;
static BOOL editValidLeaf(id s) {
    if (!isKind(s, "NSString")) return NO;
    NSUInteger n = gaLen(s);
    if (n == 0 || n > 200) return NO;
    const char *u = gaUTF8(s);
    if (!u) return NO;
    for (const char *q = u; *q; q++)
        if (*q == '/' || *q == '\\') return NO;
    if (n == 1 && u[0] == '.') return NO;
    if (n == 2 && u[0] == '.' && u[1] == '.') return NO;
    return YES;
}
static BOOL editStrEqual(id a, id b) {
    return a && b && responds(a, "isEqualToString:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqualToString:"), b);
}
static void editAddName(id out, id name) {
    if (!out || !editValidLeaf(name)) return;
    for (NSUInteger i = 0; i < MCount(out); i++)
        if (editStrEqual(MAt(out, i), name)) return;
    MV1(out, "addObject:", name);
}
// Data-container folder names for one .app folder, from its
// LCAppInfo.plist (LCContainers[].folderName + legacy LCDataUUID).
// Bookmarked (external) containers are left alone.
static id editContainerNames(id folder) {
    id out = M(CLS("NSMutableArray"), "array");
    if (!out || !editValidLeaf(folder)) return out;
    id appPath = M1(appsDirPath(), "stringByAppendingPathComponent:", folder);
    id lc = gaPlist(gaJoin(appPath, "LCAppInfo.plist"));
    id containers = gaDictGet(lc, "LCContainers");
    if (isKind(containers, "NSArray")) {
        for (NSUInteger i = 0; i < MCount(containers); i++) {
            id c = MAt(containers, i);
            if (!isKind(c, "NSDictionary")) continue;
            if (gaDictGet(c, "bookmarkData")) continue; // external
            editAddName(out, gaStr(gaDictGet(c, "folderName")));
        }
    }
    editAddName(out, gaStr(gaDictGet(lc, "LCDataUUID")));
    return out;
}
static BOOL editDirRefsContainer(id dir, id selfFolder, id name) {
    id entries = dirEntries(dir);
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (!hasSuffix(e, ".app") || editStrEqual(e, selfFolder)) continue;
        id lc = gaPlist(gaJoin(M1(dir, "stringByAppendingPathComponent:", e),
                               "LCAppInfo.plist"));
        id containers = gaDictGet(lc, "LCContainers");
        if (isKind(containers, "NSArray")) {
            for (NSUInteger j = 0; j < MCount(containers); j++) {
                id c = MAt(containers, j);
                if (isKind(c, "NSDictionary") &&
                    editStrEqual(gaStr(gaDictGet(c, "folderName")), name))
                    return YES;
            }
        }
        if (editStrEqual(gaStr(gaDictGet(lc, "LCDataUUID")), name))
            return YES;
    }
    return NO;
}
static id editAppGroupLiveContainerDir(void) {
    id cls = CLS("LCSharedUtils");
    id url = cls ? M(cls, "appGroupPath") : NULL; // NSURL or nil
    id path = url ? (isKind(url, "NSString") ? url : M(url, "path")) : NULL;
    return path ? gaJoin(path, "LiveContainer") : NULL;
}
static BOOL editContainerUsedByOther(id selfFolder, id name) {
    if (editDirRefsContainer(appsDirPath(), selfFolder, name)) return YES;
    id group = editAppGroupLiveContainerDir();
    if (group && editDirRefsContainer(gaJoin(group, "Applications"),
                                      selfFolder, name)) return YES;
    return NO;
}
// Existing on-disk paths for one container name: private
// Documents/Data/Application/<name> and shared
// <appGroup>/LiveContainer/Data/Application/<name>.
static id editContainerPaths(id name) {
    id out = M(CLS("NSMutableArray"), "array");
    if (!out || !editValidLeaf(name)) return out;
    id docs = documentsPath();
    id p1 = docs ? M1(gaJoin(gaJoin(docs, "Data"), "Application"),
                      "stringByAppendingPathComponent:", name) : NULL;
    if (p1 && fileExists(p1)) MV1(out, "addObject:", p1);
    id group = editAppGroupLiveContainerDir();
    id p2 = group ? M1(gaJoin(gaJoin(group, "Data"), "Application"),
                       "stringByAppendingPathComponent:", name) : NULL;
    if (p2 && fileExists(p2) && !editStrEqual(p2, p1))
        MV1(out, "addObject:", p2);
    return out;
}
static void editRemoveKeychain(id name) {
    id cls = CLS("LCUtils");
    if (!cls || !name) return;
    if (responds(cls, "removeAppKeychainWithDataUUID:"))
        MV1(cls, "removeAppKeychainWithDataUUID:", name);
    else if (responds(cls, "removeAppKeychain:"))
        MV1(cls, "removeAppKeychain:", name);
}
static BOOL editRemovePath(id path) {
    id fm = gaFM();
    if (!fm || !path) return NO;
    if (!fileExists(path)) return YES;
    return responds(fm, "removeItemAtPath:error:") &&
           ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(
               fm, S("removeItemAtPath:error:"), path, NULL) &&
           !fileExists(path);
}
// Clear one container dir back to just-installed: everything goes
// except LCContainerInfo.plist (container identity/keychain group).
static BOOL editClearContainer(id path) {
    id entries = dirEntries(path);
    BOOL ok = YES;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (editStrEqual(e, nsstr("LCContainerInfo.plist"))) continue;
        if (!editValidLeaf(e)) { ok = NO; continue; }
        if (!editRemovePath(M1(path, "stringByAppendingPathComponent:", e)))
            ok = NO;
    }
    return ok;
}
static void editActionDoneMain(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    gEditActionBusy = NO;
    id name = gEditName ? gEditName : nsstr("");
    id text;
    if (gEditAction == 1) {
        if (gEditFail > 0)
            text = gaAppend(nsstr("卸载未完全成功："), name);
        else if (gEditSkipped > 0)
            text = gaAppend(nsstr("已卸载（共用数据保留）："), name);
        else
            text = gaAppend(nsstr("已卸载："), name);
    } else {
        if (gEditFail > 0)
            text = gaAppend(nsstr("恢复数据未完全成功："), name);
        else if (gEditFound == 0)
            text = gaAppend(nsstr("已是刚安装状态："), name);
        else if (gEditSkipped > 0)
            text = gaAppend(nsstr("数据已恢复（共用容器跳过）："), name);
        else
            text = gaAppend(nsstr("数据已恢复到刚安装状态："), name);
    }
    gaShowToast(text, 3.5);
    if (gEditFolder) MV(gEditFolder, "release");
    if (gEditName) MV(gEditName, "release");
    gEditFolder = gEditName = NULL;
    gEditAction = 0;
    gDataVersion++;
    gGridBuilt = NO;
    rescanApps(); // app gone / data cleared: rebuild from disk
    refresh();
    if (pool) MV(pool, "release");
}
static void editActionWork(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id folder = gEditFolder;
    gEditFail = 0; gEditSkipped = 0; gEditFound = 0;
    if (folder && editValidLeaf(folder) && hasSuffix(folder, ".app")) {
        id names = editContainerNames(folder); // before app deletion
        if (gEditAction == 1) {
            // uninstall: app folder first; only then its data
            id appPath = M1(appsDirPath(),
                            "stringByAppendingPathComponent:", folder);
            if (!editRemovePath(appPath)) {
                gEditFail++;
            } else {
                for (NSUInteger i = 0; i < MCount(names); i++) {
                    id name = MAt(names, i);
                    if (editContainerUsedByOther(folder, name)) {
                        gEditSkipped++; continue;
                    }
                    id paths = editContainerPaths(name);
                    for (NSUInteger j = 0; j < MCount(paths); j++)
                        if (!editRemovePath(MAt(paths, j))) gEditFail++;
                    editRemoveKeychain(name);
                }
                // plugin-side custom name/icon for the gone app
                ensureCustomDir();
                id dict = loadCustomNames();
                if (dict && responds(dict, "mutableCopy"))
                    dict = M(dict, "mutableCopy");
                if (dict) {
                    MV1(dict, "removeObjectForKey:", folder);
                    id plist = customPlistPath();
                    if (plist && responds(dict, "writeToFile:atomically:"))
                        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                            dict, S("writeToFile:atomically:"), plist, YES);
                }
                editRemovePath(customIconPath(folder));
            }
        } else if (gEditAction == 2) {
            // reset data: keep the app, clear its container(s)
            for (NSUInteger i = 0; i < MCount(names); i++) {
                id name = MAt(names, i);
                id paths = editContainerPaths(name);
                if (MCount(paths) == 0) continue; // never launched
                if (editContainerUsedByOther(folder, name)) {
                    gEditSkipped++; continue;
                }
                gEditFound++;
                for (NSUInteger j = 0; j < MCount(paths); j++)
                    if (!editClearContainer(MAt(paths, j))) gEditFail++;
                editRemoveKeychain(name);
            }
        }
    } else {
        gEditFail++;
    }
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, editActionDoneMain);
}
static void startEditAction(NSInteger action) {
    hideMenu();
    if (!gEditMode) return; // same switch as rename/icon
    if (gEditActionBusy) {
        gaShowToast(nsstr("正在处理，请稍候…"), 2.5);
        return;
    }
    if (gSelected < 0 || (NSUInteger)gSelected >= MCount(gFolders)) return;
    id folder = MAt(gFolders, (NSUInteger)gSelected);
    id name = (NSUInteger)gSelected < MCount(gNames)
        ? MAt(gNames, (NSUInteger)gSelected) : folder;
    if (!folder) return;
    gEditActionBusy = YES;
    gEditAction = action;
    gEditFolder = retain(folder);
    gEditName = retain(name ? name : folder);
    gaShowToast(gaAppend(nsstr(action == 1 ? "正在卸载：" : "正在恢复数据："),
                         gEditName), 0);
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, NULL, editActionWork);
    else editActionWork(NULL);
}
static void helperMenuUninstall(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gEditMode) showPanel(2); else hideMenu();
}
static void helperMenuResetData(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gEditMode) showPanel(3); else hideMenu();
}
static void helperUninstallConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    startEditAction(1);
}
static void helperResetDataConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    startEditAction(2);
}
static void helperMenuAdjust(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    hideMenu();
    if (gEditMode) setJiggleMode(YES); // jiggle drag adjusts position
}
static void helperMenuRename(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showPanel(1);
}
static void helperMenuAddToFolder(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (!gFolderDefs) loadFolderDefs();
    showPanel(9);
}
static void helperMenuAddToFolderPick(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag")) return;
    if (gSelected < 0 || (NSUInteger)gSelected >= MCount(gFolders)) {
        hideMenu(); return;
    }
    id appFolder = retain(MAt(gFolders, (NSUInteger)gSelected));
    if (!appFolder || isFolderToken(appFolder) ||
        appInAnyFolder(appFolder)) {
        if (appFolder) MV(appFolder, "release");
        hideMenu(); return;
    }
    NSInteger fi = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    id def = NULL;
    BOOL isNew = NO;
    if (fi < 0) { def = createFolderDef(NULL, NULL); isNew = YES; }
    else if ((NSUInteger)fi < MCount(gFolderDefs))
        def = MAt(gFolderDefs, (NSUInteger)fi);
    id apps = folderApps(def);
    if (!def || !apps) {
        MV(appFolder, "release"); hideMenu(); return;
    }
    MV1(apps, "addObject:", appFolder);
    saveFolderDefs();
    removeGridItemAtIndex(gridIndexOfItem(appFolder));
    if (gPages) {
        for (NSUInteger pg = 0; pg < MCount(gPages); pg++) {
            id page = MAt(gPages, pg);
            if (page && responds(page, "removeObject:"))
                MV1(page, "removeObject:", appFolder);
        }
    }
    if (isNew) {
        appendFolderItem(def);
        NSInteger pg = gCurrentPage;
        if (pg < 0) pg = 0;
        if (pg > displayPageCount() - 1) pg = displayPageCount() - 1;
        id page = MAt(gPages, (NSUInteger)realForDisplayPage(pg));
        id token = tokenForFolderId(M1(def, "objectForKey:", nsstr("id")));
        if (page && token && !arrContains(page, token))
            MV1(page, "addObject:", token);
        reorderArraysToPages();
    } else updateFolderItemData(def);
    saveOrder();
    hideMenu();
    gSelected = -1;
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
    gaShowToast(nsstr("已加入文件夹"), 2.0);
    MV(appFolder, "release");
}
static void helperMenuIcon(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    hideMenu();
    gPickMode = 0;
    presentPicker();
}
static void helperMenuCancel(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gRenameField) MV(gRenameField, "resignFirstResponder");
    hideMenu();
}
static void helperRenameSave(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gSelected < 0 || (NSUInteger)gSelected >= MCount(gFolders)) { hideMenu(); return; }
    id text = gRenameField ? M(gRenameField, "text") : NULL;
    id selItem = MAt(gFolders, (NSUInteger)gSelected);
    if (isFolderToken(selItem)) {
        id def = folderDefByToken(selItem);
        BOOL empty = !text || (responds(text, "length") &&
            ((NSUInteger (*)(id, SEL))objc_msgSend)(text, S("length")) == 0);
        if (def && !empty) {
            ((void (*)(id, SEL, id, id))objc_msgSend)(def,
                S("setObject:forKey:"), text, nsstr("name"));
            saveFolderDefs();
            updateFolderItemData(def);
        }
        if (gRenameField) MV(gRenameField, "resignFirstResponder");
        hideMenu();
        gDataVersion++;
        gGridBuilt = NO;
        refresh();
        return;
    }
    ensureCustomDir();
    id dict = loadCustomNames();
    if (dict) {
        id folder = MAt(gFolders, (NSUInteger)gSelected);
        BOOL empty = !text || (responds(text, "length") &&
            ((NSUInteger (*)(id, SEL))objc_msgSend)(text, S("length")) == 0);
        if (empty) MV1(dict, "removeObjectForKey:", folder);
        else if (responds(dict, "setObject:forKey:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), text, folder);
        id path = customPlistPath();
        if (path && responds(dict, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                dict, S("writeToFile:atomically:"), path, YES);
    }
    if (gRenameField) MV(gRenameField, "resignFirstResponder");
    hideMenu();
    gDataVersion++;
    gGridBuilt = NO;
    refresh();
}
static void helperPickerDone(id self, SEL cmd, id picker, id info) {
    (void)self; (void)cmd;
    id image = info ? M1(info, "objectForKey:", nsstr("UIImagePickerControllerOriginalImage")) : NULL;
    if (image) {
        // save downscaled copy: smaller file, faster future decode
        if (gPickMode == 1) {
            saveImagePNG(downscaleImage(image, 1200), wallpaperPath());
            gWallOn = YES; // selecting a wallpaper turns it on
            savePrefs();
            postWallOnChanged(NO);
            invalidateWallpaper();
            saveWallAvg(image);
        } else if (gSelected >= 0 && (NSUInteger)gSelected < MCount(gFolders)) {
            saveImagePNG(downscaleImage(image, 144),
                         customIconPath(MAt(gFolders, (NSUInteger)gSelected)));
            rescanApps(); // refresh cached custom icon + color
        }
    }
    if (picker && responds(picker, "dismissViewControllerAnimated:completion:"))
        ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
            picker, S("dismissViewControllerAnimated:completion:"), YES, NULL);
    gGridBuilt = NO;
    refresh();
}
static void helperPickerCancel(id self, SEL cmd, id picker) {
    (void)self; (void)cmd;
    if (picker && responds(picker, "dismissViewControllerAnimated:completion:"))
        ((void (*)(id, SEL, BOOL, id))objc_msgSend)(
            picker, S("dismissViewControllerAnimated:completion:"), YES, NULL);
}

static void installCallback(void *ctx) {
    (void)ctx;
    if (!isHost()) { gNotHost = YES; return; }
    // Mark before any refresh below: a hook firing re-entrantly
    // during install must see the install as done, not recurse.
    gInstallDone = YES;
    Class nsObject = objc_getClass("NSObject");
    if (!nsObject) return;
    Class helperCls = objc_getClass("LCSimpleGridHelper");
    if (!helperCls) {
        helperCls = objc_allocateClassPair(nsObject, "LCSimpleGridHelper", 0);
        if (!helperCls) return;
        class_addMethod(helperCls, S("installGrid:"), (IMP)helperInstall, "v@:@");
        class_addMethod(helperCls, S("rotationAssert:"), (IMP)helperRotationAssert, "v@:@");
        class_addMethod(helperCls, S("appLifecycle:"), (IMP)helperLifecycle, "v@:@");
        class_addMethod(helperCls, S("deviceOrientation:"), (IMP)helperDeviceOrientation, "v@:@");
        class_addMethod(helperCls, S("goHomePage:"), (IMP)helperGoHomePage, "v@:@");
        class_addMethod(helperCls, S("goHomePageAssert:"), (IMP)helperGoHomePageAssert, "v@:@");
        class_addMethod(helperCls, S("appInstalled:"), (IMP)helperAppInstalled, "v@:@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldRecognizeSimultaneouslyWithGestureRecognizer:"), (IMP)helperShouldSimultaneous, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldRequireFailureOfGestureRecognizer:"), (IMP)helperShouldRequireFailure, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldBeRequiredToFailByGestureRecognizer:"), (IMP)helperShouldRequireFailure, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldReceiveTouch:"), (IMP)helperShouldReceiveTouch, "B@:@@");
        class_addMethod(helperCls, S("appTapped:event:"), (IMP)helperAppTapped, "v@:@@");
        class_addMethod(helperCls, S("launchCoverCheck:"), (IMP)helperLaunchCoverCheck, "v@:@");
        class_addMethod(helperCls, S("launchCoverRemove:"), (IMP)helperLaunchCoverRemove, "v@:@");
        class_addMethod(helperCls, S("jiggleDone:"), (IMP)helperJiggleDone, "v@:@");
        class_addMethod(helperCls, S("jiggleTap:"), (IMP)helperJiggleTap, "v@:@");
        class_addMethod(helperCls, S("exitJiggle:"), (IMP)helperExitJiggle, "v@:@");
        class_addMethod(helperCls, S("runningDotsSync:"), (IMP)helperRunningDotsSync, "v@:@");
        class_addMethod(helperCls, S("pressDown:"), (IMP)helperPressDown, "v@:@");
        class_addMethod(helperCls, S("pressUp:"), (IMP)helperPressUp, "v@:@");
        class_addMethod(helperCls, S("cardPressDown:event:"), (IMP)helperCardPressDown, "v@:@@");
        class_addMethod(helperCls, S("cardPressUp:"), (IMP)helperCardPressUp, "v@:@");
        class_addMethod(helperCls, S("scrollViewDidScroll:"), (IMP)helperScrollDidScroll, "v@:@");
        class_addMethod(helperCls, S("scrollViewDidEndDecelerating:"), (IMP)helperScrollDidEndDecelerating, "v@:@");
        class_addMethod(helperCls, S("scrollViewDidEndDragging:willDecelerate:"), (IMP)helperScrollDidEndDragging, "v@:@B");
        class_addMethod(helperCls, S("menuRename:"), (IMP)helperMenuRename, "v@:@");
        class_addMethod(helperCls, S("menuAdjust:"), (IMP)helperMenuAdjust, "v@:@");
        class_addMethod(helperCls, S("menuAddToFolder:"), (IMP)helperMenuAddToFolder, "v@:@");
        class_addMethod(helperCls, S("menuAddToFolderPick:"), (IMP)helperMenuAddToFolderPick, "v@:@");
        class_addMethod(helperCls, S("menuIcon:"), (IMP)helperMenuIcon, "v@:@");
        class_addMethod(helperCls, S("menuCancel:"), (IMP)helperMenuCancel, "v@:@");
        class_addMethod(helperCls, S("menuUninstall:"), (IMP)helperMenuUninstall, "v@:@");
        class_addMethod(helperCls, S("menuResetData:"), (IMP)helperMenuResetData, "v@:@");
        class_addMethod(helperCls, S("uninstallConfirm:"), (IMP)helperUninstallConfirm, "v@:@");
        class_addMethod(helperCls, S("resetDataConfirm:"), (IMP)helperResetDataConfirm, "v@:@");
        class_addMethod(helperCls, S("renameSave:"), (IMP)helperRenameSave, "v@:@");
        class_addMethod(helperCls, S("editSwitchChanged:"), (IMP)helperEditSwitch, "v@:@");
        class_addMethod(helperCls, S("layoutTapped:"), (IMP)helperLayoutTapped, "v@:@");
        class_addMethod(helperCls, S("cardLongPressed:"), (IMP)helperCardLongPressed, "v@:@");
        class_addMethod(helperCls, S("folderSwitchChanged:"), (IMP)helperFolderSwitch, "v@:@");
        class_addMethod(helperCls, S("privacySwitchChanged:"), (IMP)helperPrivacySwitch, "v@:@");
        class_addMethod(helperCls, S("privacyPassTapped:"), (IMP)helperPrivacyPassTapped, "v@:@");
        class_addMethod(helperCls, S("privacyPassOK:"), (IMP)helperPrivacyPassOK, "v@:@");
        class_addMethod(helperCls, S("privacySetSave:"), (IMP)helperPrivacySetSave, "v@:@");
        class_addMethod(helperCls, S("privacyCancel:"), (IMP)helperPrivacyCancel, "v@:@");
        class_addMethod(helperCls, S("privacyRestoreRetry:"), (IMP)helperPrivacyRestoreRetry, "v@:@");
        class_addMethod(helperCls, S("privacyRestoreAssert:"), (IMP)helperPrivacyRestoreAssert, "v@:@");
        class_addMethod(helperCls, S("dragEdgeFlip:"), (IMP)helperDragEdgeFlip, "v@:@");
        class_addMethod(helperCls, S("dragAutoScroll:"), (IMP)helperDragAutoScroll, "v@:@");
        class_addMethod(helperCls, S("settingsTapped:"), (IMP)helperSettingsTapped, "v@:@");
        class_addMethod(helperCls, S("addTapped:"), (IMP)helperAddTapped, "v@:@");
        class_addMethod(helperCls, S("navSwitchRetry:"), (IMP)helperNavSwitchRetry, "v@:@");
        class_addMethod(helperCls, S("navSwitchChanged:"), (IMP)helperNavSwitch, "v@:@");
        class_addMethod(helperCls, S("orbLongSwitchChanged:"), (IMP)helperOrbLongSwitch, "v@:@");
        class_addMethod(helperCls, S("addFlowCheck:"), (IMP)helperAddFlowCheck, "v@:@");
        class_addMethod(helperCls, S("addFlowRescan:"), (IMP)helperAddFlowRescan, "v@:@");
        class_addMethod(helperCls, S("settingsClose:"), (IMP)helperSettingsClose, "v@:@");
        class_addMethod(helperCls, S("gridSwitchChanged:"), (IMP)helperGridSwitch, "v@:@");
        class_addMethod(helperCls, S("wallModeTapped:"), (IMP)helperWallModeTapped, "v@:@");
        class_addMethod(helperCls, S("wallOnChanged:"), (IMP)helperWallOnChanged, "v@:@");
        class_addMethod(helperCls, S("imagePickerController:didFinishPickingMediaWithInfo:"), (IMP)helperPickerDone, "v@:@@");
        class_addMethod(helperCls, S("imagePickerControllerDidCancel:"), (IMP)helperPickerCancel, "v@:@");
        class_addMethod(helperCls, S("documentPicker:didPickDocumentsAtURLs:"), (IMP)helperDocPickerDone, "v@:@@");
        class_addMethod(helperCls, S("documentPickerWasCancelled:"), (IMP)helperDocPickerCancel, "v@:@");
        class_addMethod(helperCls, S("gridAddToastHide:"), (IMP)helperGridAddToastHide, "v@:@");
        class_addMethod(helperCls, S("gridAddPoll:"), (IMP)helperGridAddPoll, "v@:@");
        class_addMethod(helperCls, S("folderClose:"), (IMP)helperFolderClose, "v@:@");
        class_addMethod(helperCls, S("menuFolderRename:"), (IMP)helperMenuFolderRename, "v@:@");
        class_addMethod(helperCls, S("menuFolderDelete:"), (IMP)helperMenuFolderDelete, "v@:@");
        class_addMethod(helperCls, S("folderDeleteConfirm:"), (IMP)helperFolderDeleteConfirm, "v@:@");
        class_addMethod(helperCls, S("folderMemberTapped:event:"), (IMP)helperFolderMemberTapped, "v@:@@");
        class_addMethod(helperCls, S("folderRemoveTapped:"), (IMP)helperFolderRemoveTapped, "v@:@");
        class_addMethod(helperCls, S("folderRemovePick:"), (IMP)helperFolderRemovePick, "v@:@");
        class_addMethod(helperCls, S("folderAddTapped:"), (IMP)helperFolderAddTapped, "v@:@");
        class_addMethod(helperCls, S("folderAddBack:"), (IMP)helperFolderAddBack, "v@:@");
        class_addMethod(helperCls, S("folderAddPick:"), (IMP)helperFolderAddPick, "v@:@");
        class_addMethod(helperCls, S("newFolderTapped:"), (IMP)helperNewFolderTapped, "v@:@");
        class_addMethod(helperCls, S("dragHoverArm:"), (IMP)helperDragHoverArm, "v@:@");
        objc_registerClassPair(helperCls);
    }
    if (!gHelper) gHelper = retain(M((id)helperCls, "new"));
    if (!gHelper) return;
    if (!gObserversInstalled) {
        gObserversInstalled = YES;
        id center = M(CLS("NSNotificationCenter"), "defaultCenter");
        const char *names[] = {
            "UIApplicationDidBecomeActiveNotification",
            "UIApplicationWillResignActiveNotification",
            "UISceneDidActivateNotification",
            "UISceneWillDeactivateNotification",
        };
        for (int i = 0; i < 4; i++)
            if (center && responds(center, "addObserver:selector:name:object:"))
                ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                    center, S("addObserver:selector:name:object:"),
                    gHelper, S("appLifecycle:"), nsstr(names[i]), NULL);
        // Device orientation must be generating for the physical
        // upright check in effectiveHostSize and for the change
        // notification that re-judges size on uprighting.
        id dev = M(CLS("UIDevice"), "currentDevice");
        if (dev && responds(dev, "beginGeneratingDeviceOrientationNotifications"))
            MV(dev, "beginGeneratingDeviceOrientationNotifications");
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("deviceOrientation:"),
                nsstr("UIDeviceOrientationDidChangeNotification"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("goHomePage:"),
                nsstr("LCSimpleGridGoHomePageNotification"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("appInstalled:"),
                nsstr("LCSimpleGridAppInstalledNotification"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("wallOnChanged:"),
                nsstr("LCWallpaperOnChanged"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("exitJiggle:"),
                nsstr("LCExitJiggleNotification"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("runningDotsSync:"),
                nsstr("LCOrbitTaskSwitcherDidDismissNotification"), NULL);
    }
    if (gInstallTime == 0) gInstallTime = nowSeconds();
    loadEditModeOnce(); // prefs incl. cached wallpaper average color
    installSwizzles();
    // v11.18 fast entry: in the constructor early phase, if the
    // host view already exists (dlopen after launch), cover
    // synchronously right now -- wallpaper-average placeholder
    // first, wallpaper decoded before the cover, card scan async
    // so it never blocks the first frame. Pre-UIApplicationMain
    // (no host view yet) keep the old behavior: swizzles only,
    // viewWillAppear hook covers the first App frame, and the
    // async install below follows on the main queue.
    if (gEarlyInstall && !hostView()) return;
    // decode wallpaper BEFORE first cover so first frame already
    // shows wallpaper over its average color, not a blank swap
    if (gEnabled) (void)cachedWallpaper();
    // Cover immediately, delayed call is only a fallback for
    // when the host view was not ready yet. The persisted cache
    // is adopted one main-queue turn later (cover-first, see
    // coldCacheCallback): loading it + building every card in
    // this first-appearance turn held the launch screen and
    // read as a black beat. Frame 1 = wallpaper cover + header
    // (+ simple-mode dock hiding in refresh), cards batch in
    // whole after the launch animation, calibration after that.
    if (gEnabled && !gFolders) scheduleColdCacheLoad();
    else if (gEnabled && !gScanned) scanAppsAsync();
    refresh();
    if (gEarlyInstall) return; // async pass re-runs as fallback
    // one-shot delayed install (0.1s; viewDidAppear also refreshes)
    if (responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("installGrid:"), NULL, 0.1);
    else
        refresh();
}

__attribute__((constructor)) static void lcSimpleGridInit(void) {
#ifdef LC_FUSED
    // Fused with the floating-ball module (real ObjC classes in the
    // same image): never FULL-install synchronously during dyld
    // image initialization. Sync install in the fused image
    // crashed on launch. But queueing everything on the main
    // queue let the host's native App page render before the
    // grid cover existed (cold-start flash). Compromise: arm
    // only the appearance hooks synchronously here; the first
    // appearance completes the install in the same runloop turn
    // (ensureInstalled), and the async pass stays as fallback.
    armAppearanceHooksEarly();
    dispatch_async_f(&_dispatch_main_q, NULL, installCallback);
#else
    // v11.4 anti-flash: install synchronously when already on the
    // main thread (usual dlopen-at-launch case) so swizzles + cover
    // exist before the host's first page frame; the old async hop
    // could land after the original list was already on screen.
    void *fn = dlsym((void *)-2, "pthread_main_np");
    int onMain = fn ? ((int (*)(void))fn)() : 0;
    if (onMain) {
        gEarlyInstall = YES;
        installCallback(NULL); // swizzles in before first frame
        gEarlyInstall = NO;
    }
    dispatch_async_f(&_dispatch_main_q, NULL, installCallback);
#endif
}
