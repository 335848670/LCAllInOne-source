// LCSourcesGrid.c v2 — 源页面网格插件 (independent dylib), simplified.
// Main page only: title, search + updates row, source grid cards.
// Settings: grid switch, separate long-press delete and
// long-press reorder switches (anti-mistouch, like App page),
// add source, display scheme, restore ignored. Source list
// long-press (switch on): hold still = delete confirm, drag =
// reorder (persisted to LCAltStoreSourceURLs order). Wallpaper
// follows the App page (no entry
// here). Manual refresh only: entering the page shows
// cached sources/count, never auto-parses or fetches (no lag);
// top-left refresh button reloads catalogs + update count.
// App lists parse from in-memory catalogs on entering a source /
// searching / updates.
// Per-app current-vs-latest version, update highlight, ignore.
// Data: prefers the existing LCSourceView plugin at runtime
// (LCSVStore shared -> addresses / catalogFor: / installed,
//  LCSVCatalog {name,icon,apps}, LCSVApp {name,bundleID,version,
//  build,icon,download,developer,summary}, LCSVInstalledVersion
//  {version,build,displayVersion}); falls back to scanning
//  Documents (AltStoreSourceCache/*.json, source JSON/plist) and
//  NSUserDefaults LCAltStoreSourceURLs (fetched on a bg queue),
//  installed versions from Documents/Applications/*/Info.plist.
// Simple page: title, search + App updates on one row, grid.
// Settings keeps only essentials; no module/tweak update content.
// Only libobjc + libSystem linked; UIKit/Foundation via runtime.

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
typedef struct { CGFloat top, left, bottom, right; } EdgeInsets_;
typedef struct { CGFloat a, b, c, d, tx, ty; } AffineTransform_;
typedef void *CGImageRef_;
typedef void *CGContextRef_;
typedef void *CGColorSpaceRef_;

extern Class objc_getClass(const char *name);
extern SEL sel_registerName(const char *name);
extern id objc_msgSend(id self, SEL op, ...);
extern Class objc_allocateClassPair(Class superclass, const char *name, long extraBytes);
extern void objc_registerClassPair(Class cls);
extern BOOL class_addMethod(Class cls, SEL name, IMP imp, const char *types);
typedef struct objc_method *Method;
extern Method class_getInstanceMethod(Class cls, SEL name);
// class_getClassMethod / objc_copyClassList / free are not in
// the link stubs; resolved via dlsym at runtime (see findLCSVClass).
extern IMP method_getImplementation(Method m);
extern IMP method_setImplementation(Method m, IMP imp);
extern const char *class_getName(Class cls);
extern Class object_getClass(id obj);
extern char *strstr(const char *, const char *);
extern void *dlsym(void *handle, const char *symbol);
typedef struct dispatch_queue_s *dispatch_queue_t;
extern struct dispatch_queue_s _dispatch_main_q;
extern void dispatch_async_f(dispatch_queue_t q, void *ctx, void (*fn)(void *));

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
static void MVInsets(id o, const char *sel, EdgeInsets_ in) {
    if (o && responds(o, sel)) ((void (*)(id, SEL, EdgeInsets_))objc_msgSend)(o, S(sel), in);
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
static BOOL classNameContains(id o, const char *sub) {
    if (!o) return NO;
    const char *n = class_getName(object_getClass(o));
    return n && strstr(n, sub) != NULL;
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
// Scrolling must start from a card, not only from blank gaps
// (same fix as the App page): cards are UIButtons receiving the
// touch at once (delaysContentTouches=NO), and UIScrollView's
// default touchesShouldCancelInContentView: returns NO for
// UIControl content, which prevents the scroll from starting
// at all. This subclass always allows cancelling the content
// touch once the finger moves far enough to scroll; a still
// tap / long-press is untouched.
static BOOL sourceScrollShouldCancel(id self, SEL cmd, id view) {
    (void)self; (void)cmd; (void)view;
    return YES;
}
static id sourceScrollViewClass(void) {
    Class cls = objc_getClass("LCSourcesGridScrollView");
    if (cls) return (id)cls;
    Class sup = objc_getClass("UIScrollView");
    if (!sup) return NULL;
    cls = objc_allocateClassPair(sup, "LCSourcesGridScrollView", 0);
    if (!cls) return (id)sup; // fall back: plain scroll view
    class_addMethod(cls, S("touchesShouldCancelInContentView:"),
                    (IMP)sourceScrollShouldCancel, "B@:@");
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
static BOOL strEq(id a, const char *b) {
    return a && responds(a, "isEqualToString:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqualToString:"), nsstr(b));
}
static id asString(id o) {
    if (!o) return NULL;
    if (isKind(o, "NSString")) return o;
    if (isKind(o, "NSURL")) return M(o, "absoluteString");
    if (responds(o, "description")) return M(o, "description");
    return NULL;
}
extern int strcmp(const char *, const char *);
static id keyStr(const char *k) {
    // Cached key strings: parse/rebuild do thousands of dictGet/Set
    // and each used to allocate a fresh NSString for the key.
    // Called from background parse threads AND the main thread:
    // publish value-first then name with release stores (same
    // pattern as S()), reserve slots atomically, skip slots a
    // racing insert has reserved but not published yet. A race
    // can leave a duplicate entry; semantics are unchanged.
    static const char *names[96];
    static id values[96];
    static int used = 0;
    int n = __atomic_load_n(&used, __ATOMIC_ACQUIRE);
    if (n > 96) n = 96;
    for (int i = 0; i < n; i++) {
        const char *name = __atomic_load_n(&names[i], __ATOMIC_ACQUIRE);
        if (name && (name == k || strcmp(name, k) == 0))
            return __atomic_load_n((void **)&values[i], __ATOMIC_ACQUIRE);
    }
    id v = retain(nsstr(k));
    int slot = __atomic_fetch_add(&used, 1, __ATOMIC_ACQ_REL);
    if (slot < 96) {
        __atomic_store_n((void **)&values[slot], v, __ATOMIC_RELEASE);
        __atomic_store_n(&names[slot], k, __ATOMIC_RELEASE);
    }
    return v;
}
static id dictGet(id d, const char *k) {
    return (d && responds(d, "objectForKey:")) ? M1(d, "objectForKey:", keyStr(k)) : NULL;
}
static void dictSet(id d, const char *k, id v) {
    if (d && v && responds(d, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(d, S("setObject:forKey:"), v, keyStr(k));
}
static id newDict(void) { return M(CLS("NSMutableDictionary"), "dictionary"); }
static id newArray(void) { return M(CLS("NSMutableArray"), "array"); }
static void arrAdd(id a, id o) { if (a && o) MV1(a, "addObject:", o); }
static double nowSeconds(void) {
    id cls = CLS("NSDate");
    return (cls && responds(cls, "timeIntervalSinceReferenceDate"))
        ? ((double (*)(id, SEL))objc_msgSend)(cls, S("timeIntervalSinceReferenceDate")) : 0;
}

// ---- state ----
static BOOL gEnabled = YES;         // grid on source page, persisted
static BOOL gPrefsLoaded = NO;
static BOOL gNativeMode = NO;       // user tapped 原生: overlay hidden
static NSInteger gMode = 0;         // 0 sources, 1 apps
static NSInteger gFilter = 0;       // 0 all (in source/search), 1 updates only
static id gSourceFilter = NULL;     // source name or NULL = all sources
static id gQuery = NULL;            // search text
static id gSources = NULL;          // [{name,address,icon,count}]
static id gApps = NULL;            // [{name,bundle,version,build,icon,source,download,developer,summary,installed}]
static id gAppObjs = NULL;          // parallel LCSVApp objects or NSNull
static id gVisible = NULL;          // NSNumber indices into gApps/gSources
static BOOL gDataLoaded = NO;
static BOOL gLoading = NO;
static id gIgnored = NULL;          // bundleID -> ignored latest version
static id gIgnoredForever = NULL;   // bundleID -> 1, never remind again
static id gHelper = NULL;
static id gOverlay = NULL;          // root container view
static id gSecondaryView = NULL;    // embedded secondary-menu host view, retained
static id gWallView = NULL, gShadeView = NULL;
static id gHeaderView = NULL;
static id gSearchField = NULL;
static id gSearchPlaceholder = NULL; // own dark placeholder label (system attributedPlaceholder stayed faint on device)
static id gUpdatesBtn = NULL;
static id gContentScroll = NULL;
static CGFloat gContentTop = 0; // header+search height; used as scroll top inset so the pull spinner sits below the search row, cards start at content y=8
static id gFloatBtn = NULL;         // 网格 return pill in native mode
static id gPanelView = NULL;        // settings/detail dim view
static BOOL gRefreshing = NO;
static BOOL gRefreshPending = NO;
static BOOL gSwizzled = NO;
static BOOL gObservers = NO;
static CGFloat gBuiltW = 0, gBuiltH = 0;
static id gWallImage = NULL;
static BOOL gWallTried = NO;
static id gIconCache = NULL;        // url -> UIImage
static id gIconColorCache = NULL;   // url -> UIColor (icon average)
static BOOL gIconFetchScheduled = NO;
static BOOL gAppsLoadedAll = NO;    // all sources' apps parsed
static id gAppsLoadedSource = NULL; // single source name parsed, or NULL
static NSInteger gCachedUpdateCount = -1;
static BOOL gCountParseScheduled = NO;
static BOOL gFallbackScheduled = NO;
static NSInteger gInstalledCount = -1; // diagnostics: installed apps found
static NSInteger gMatchedCount = -1;   // diagnostics: source apps matched installed
static id gBgAddresses = NULL;     // captured on main for bg fetch
static id gBgInstalledMap = NULL;  // captured on main for bg parse
static BOOL gManualRefreshing = NO; // only manual refresh may load/fetch
static NSInteger gManualGen = 0;    // refresh generation: bumped per
                                    // manual refresh and on spinner
                                    // cancel; stale callbacks check it
static NSInteger gDataWorkGen = -1; // generation the running bg fetch serves
static id gRefreshControl = NULL;   // pull-to-refresh, ended when done
static id gRefreshSpinner = NULL;   // THE one visible refresh spinner (below search row)
static NSInteger gCatalogsMissing = 0; // persisted, shown before apps load
static NSInteger gDataVersion = 0;  // bump to invalidate refresh signature
static NSInteger gBuiltMode = -1, gBuiltFilter = -1, gBuiltDataVersion = -1;
static id gBuiltQuery = NULL, gBuiltSourceFilter = NULL, gLastHostView = NULL;
static NSInteger gBuiltCols = 0;
static BOOL gBuiltWall = NO;
static BOOL gBuiltDark = NO;
static BOOL gBuiltManual = NO;
// Host install alert on source page: the host's SwiftUI alert is
// anchored to the App tab view; while the source tab is selected
// that view is off-window, so UIKit/SwiftUI defers the alert
// until the user visits the App page. Track a pending-install
// window so off-window host presentations can be redirected to
// the visible source page (and, if SwiftUI never even calls
// present, the App view can be anchored invisibly below the
// source overlay just long enough for the alert to appear).
static double gHostAlertPendingUntil = 0;
static double gHostAlertStartedAt = 0;
static BOOL gHostAlertSaw = NO;
static id gHostAnchorView = NULL;
static id gHostAnchorHost = NULL;
static id gHostAnchorVC = NULL;   // retained while anchored
static BOOL gHostAnchorAppeared = NO; // we sent appearance transition
static NSInteger gCols = 2;          // display scheme: one or two per row
static BOOL gWallOn = YES; // follows App page __wallOn__ + wallpaper.png
static BOOL gLayoutLoaded = NO;
static BOOL gSourceDeleteMode = YES; // long-press delete gate
static BOOL gSourceReorderMode = YES; // long-press drag reorder gate
static id gRemovedSourceAddresses = NULL; // session: deleted, stale store must not resurrect
static id gRemovedSourceNames = NULL;
static id gSourceCardViews = NULL; // visible source cards, drag reorder
static id gDragSourceCard = NULL;
static NSInteger gDragSourcePos = -1, gDragSourceIdx = -1, gDragTargetPos = -1;
static CGFloat gDragStartContentY = 0, gDragCardStartCenterY = 0;
static CGFloat gDragLastOverlayY = 0;
static BOOL gDragSourceMoved = NO, gDragAutoScheduled = NO;
static id gDragAutoLink = NULL;          // CADisplayLink edge auto-scroll
static double gDragAutoLastTs = 0;
static void sourceDragStopAuto(void);
static BOOL gSourceDeleteMenuShown = NO; // delete choice popped at long-press threshold
static id gSourceListGesture = NULL; // single overlay long-press for source reorder/delete
static id gSourceBackSwipe = NULL;   // right-swipe back inside a source
static id gSourceBackEdgePan = NULL; // left-edge pan back inside a source
static BOOL gSourceBackEdgeFired = NO;
static BOOL gSourceJiggle = NO; // iOS-native jiggle: long-press once, drag any source continuously
static id gSourceJiggleDoneBtn = NULL;
static id gSourceJiggleTap = NULL;
static void setSourceJiggle(BOOL on);
static double gSuppressCardTapUntil = 0;
static id gPendingDeleteSource = NULL;
static id gAddSourceField = NULL;
static id gAddingSourceAddresses = NULL;
static BOOL gAnimateNextContent = NO;
static BOOL gForcePanelAnim = NO;
static double gHostAnchorOrigAlpha = 1;
static BOOL gHostAnchorOrigInteract = YES;
static id gHostAnchorOrigSuperview = NULL; // weak: tab controller owns it
static NSInteger gHostAnchorOrigIndex = -1;
static CGRect gHostAnchorOrigFrame = {0, 0, 0, 0};
static NSInteger gHostAnchorOrigAutoresizing = 0;

static void refresh(void);
static void hostAnchorRestore(BOOL removeFromHost);
static NSUInteger bgTaskBegin(id name);
static void bgTaskEnd(NSUInteger task);
static id topVisibleVC(void);
static void endSpinnerUI(void);
static void rebuildContent(void);
static void ensureSourceListGesture(void);
static void ensureSourceBackGestures(void);
static void helperBackTapped(id self, SEL cmd, id sender);
static id appendStr(id a, id b);
static void loadData(BOOL force);
static void ensureAppsLoaded(id onlySource); // NULL = all sources
static void recomputeCounts(void);
static void scheduleCountParse(void);
static void triggerCatalogLoad(BOOL refresh);
static id storeShared(void);
static void refreshInstalledFields(void);
static void showToast(id text);
static id installedMapFromStore(id store);
static void fillInstalledFromDisk(id map);

static id documentsPath(void) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (!fm || !responds(fm, "URLsForDirectory:inDomains:")) return NULL;
    id urls = ((id (*)(id, SEL, NSUInteger, NSUInteger))objc_msgSend)(
        fm, S("URLsForDirectory:inDomains:"), 9, 1);
    return MCount(urls) ? M(MAt(urls, 0), "path") : NULL;
}
static id cachesPath(void) {
    // LCSourceView cache lives in Library/Caches (NSCachesDirectory=13),
    // NOT Documents: CacheURL uses URLsForDirectory:13 + SHA256(address)
    // hex + ".json" under AltStoreSourceCache/ (or LCSourceView/).
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (!fm || !responds(fm, "URLsForDirectory:inDomains:")) return NULL;
    id urls = ((id (*)(id, SEL, NSUInteger, NSUInteger))objc_msgSend)(
        fm, S("URLsForDirectory:inDomains:"), 13, 1);
    return MCount(urls) ? M(MAt(urls, 0), "path") : NULL;
}
static id pathJoin(id a, const char *b) {
    return a ? M1(a, "stringByAppendingPathComponent:", nsstr(b)) : NULL;
}
static BOOL fileExists(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    return fm && path && responds(fm, "fileExistsAtPath:") &&
           ((BOOL (*)(id, SEL, id))objc_msgSend)(fm, S("fileExistsAtPath:"), path);
}
static id dirEntries(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    if (!fm || !path || !responds(fm, "contentsOfDirectoryAtPath:error:")) return NULL;
    return ((id (*)(id, SEL, id, id *))objc_msgSend)(
        fm, S("contentsOfDirectoryAtPath:error:"), path, NULL);
}
static id prefsDir(void) { return pathJoin(documentsPath(), "LCSourcesGrid"); }
static id prefsPath(void) { return pathJoin(prefsDir(), "prefs.plist"); }
static void ensurePrefsDir(void) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id dir = prefsDir();
    if (fm && dir && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            dir, YES, NULL, NULL);
}
static void loadPrefsOnce(void) {
    if (gPrefsLoaded) return;
    gPrefsLoaded = YES;
    gIgnored = retain(newDict());
    gIgnoredForever = retain(newDict());
    id path = prefsPath();
    id cls = CLS("NSDictionary");
    id d = (cls && path && fileExists(path) && responds(cls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), path)
        : NULL;
    if (!d) return;
    id en = dictGet(d, "enabled");
    if (en && responds(en, "boolValue")) gEnabled = MB(en, "boolValue");
    id cs = dictGet(d, "cachedSources");
    if (isKind(cs, "NSArray") && MCount(cs) > 0 && MCount(gSources) == 0) {
        id arr = retain(newArray());
        for (NSUInteger i = 0; i < MCount(cs); i++) {
            id sd0 = MAt(cs, i);
            if (!isKind(sd0, "NSDictionary")) continue;
            id sd = newDict(); // mutable copy: badges get updated
            const char *keys[5] = {"name", "address", "icon", "count", "updates"};
            for (int k = 0; k < 5; k++) {
                id v = dictGet(sd0, keys[k]);
                if (v) dictSet(sd, keys[k], v);
            }
            if (dictGet(sd, "name")) arrAdd(arr, sd);
        }
        if (MCount(arr) > 0) gSources = arr;
        else MV(arr, "release");
    }
    id ca = dictGet(d, "cachedApps");
    if (isKind(ca, "NSArray") && MCount(ca) > 0 && MCount(gApps) == 0) {
        id arr = retain(newArray());
        id objs = retain(newArray());
        const char *akeys[15] = {"name","bundle","version","build","icon",
            "source","sourceAddress","download","downloads","developer","summary","installed",
            "installedVersion","installedBuild","linkBroken"};
        for (NSUInteger i = 0; i < MCount(ca); i++) {
            id a0 = MAt(ca, i);
            if (!isKind(a0, "NSDictionary")) continue;
            id a = newDict();
            for (int k = 0; k < 15; k++) {
                id v = dictGet(a0, akeys[k]);
                if (v) dictSet(a, akeys[k], v);
            }
            if (dictGet(a, "name")) {
                arrAdd(arr, a);
                arrAdd(objs, M(CLS("NSNull"), "null"));
            }
        }
        if (MCount(arr) > 0) {
            gApps = arr; gAppObjs = objs; gAppsLoadedAll = YES;
        } else { MV(arr, "release"); MV(objs, "release"); }
    }
    id cuc = dictGet(d, "cachedUpdateCount");
    if (cuc && responds(cuc, "integerValue"))
        gCachedUpdateCount = ((NSInteger (*)(id, SEL))objc_msgSend)(cuc, S("integerValue"));
    const char *igKeys[2] = {"ignored", "ignoredForever"};
    id igDicts[2] = {gIgnored, gIgnoredForever};
    for (int t = 0; t < 2; t++) {
        id ig = dictGet(d, igKeys[t]);
        if (!ig || !isKind(ig, "NSDictionary")) continue;
        id keys = M(ig, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            id v = M1(ig, "objectForKey:", k);
            if (k && v && responds(igDicts[t], "setObject:forKey:"))
                ((void (*)(id, SEL, id, id))objc_msgSend)(igDicts[t], S("setObject:forKey:"), v, k);
        }
    }
}
// prefs.plist has exactly one writer queue: savePrefs snapshots
// and saveLayout read-merge-writes both run here in call order,
// so a queued snapshot can no longer land after (and revert) a
// newer layout change, nor a layout merge resurrect stale keys
// over a newer snapshot.
static dispatch_queue_t prefsSaveQueue(void) {
    static dispatch_queue_t saveQ = NULL;
    if (!saveQ) {
        void *fn = dlsym((void *)-2, "dispatch_queue_create");
        if (fn) saveQ = ((dispatch_queue_t (*)(const char *, void *))fn)(
            "lcsg.save", NULL);
    }
    return saveQ;
}
static void savePrefsWork(void *ctx) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id jobData = (id)ctx;
    id *job = (jobData && responds(jobData, "mutableBytes"))
        ? (id *)M(jobData, "mutableBytes") : NULL;
    if (job && job[0] && job[1] && responds(job[0], "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            job[0], S("writeToFile:atomically:"), job[1], YES);
    if (job && job[0]) MV(job[0], "release");
    if (job && job[1]) MV(job[1], "release");
    if (jobData) MV(jobData, "release");
    if (pool) MV(pool, "release");
}
static void savePrefs(void) {
    ensurePrefsDir();
    id d = newDict();
    if (!d) return;
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithBool:")) {
        dictSet(d, "enabled", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gEnabled));
        dictSet(d, "sourceDeleteMode", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gSourceDeleteMode));
        dictSet(d, "sourceReorderMode", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gSourceReorderMode));
    }
    if (numCls && responds(numCls, "numberWithInteger:"))
        dictSet(d, "cols", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), gCols));
    // copies: the write now happens on a bg queue while the UI may
    // keep mutating the live containers
    id dictCls = CLS("NSDictionary");
    if (gIgnored && dictCls && responds(dictCls, "dictionaryWithDictionary:"))
        dictSet(d, "ignored", M1(dictCls, "dictionaryWithDictionary:", gIgnored));
    if (gIgnoredForever && dictCls && responds(dictCls, "dictionaryWithDictionary:"))
        dictSet(d, "ignoredForever",
                M1(dictCls, "dictionaryWithDictionary:", gIgnoredForever));
    if (gSources) { // empty array too: deleting the last source must clear cache
        id sarr = newArray();
        for (NSUInteger i = 0; i < MCount(gSources); i++) {
            id sd = MAt(gSources, i);
            arrAdd(sarr, (dictCls && isKind(sd, "NSDictionary") &&
                          responds(dictCls, "dictionaryWithDictionary:"))
                ? M1(dictCls, "dictionaryWithDictionary:", sd) : sd);
        }
        dictSet(d, "cachedSources", sarr);
    }
    if (gAppsLoadedAll && gApps) { // empty too, same reason
        // Persist app records so entering a source / updates after
        // restart shows data immediately, never an empty page.
        id arr = newArray();
        const char *akeys[15] = {"name","bundle","version","build","icon",
            "source","sourceAddress","download","downloads","developer","summary","installed",
            "installedVersion","installedBuild","linkBroken"};
        for (NSUInteger i = 0; i < MCount(gApps); i++) {
            id a0 = MAt(gApps, i);
            id a = newDict();
            for (int k = 0; k < 15; k++) {
                id v = dictGet(a0, akeys[k]);
                if (v) dictSet(a, akeys[k], v);
            }
            arrAdd(arr, a);
        }
        dictSet(d, "cachedApps", arr);
    }
    if (numCls && gCachedUpdateCount >= 0 && responds(numCls, "numberWithInteger:"))
        dictSet(d, "cachedUpdateCount", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), gCachedUpdateCount));
    id path = prefsPath();
    if (!path) return;
    // Serialize + write off the main thread (cachedApps is ~654
    // records; this ran synchronously on every ignore/settings tap).
    // Shared serial queue (see prefsSaveQueue) keeps ordering
    // against saveLayout merges too.
    dispatch_queue_t saveQ = prefsSaveQueue();
    id jobData = NULL; id *job = NULL;
    {
        id cls = CLS("NSMutableData");
        if (cls && responds(cls, "dataWithLength:"))
            jobData = retain(((id (*)(id, SEL, NSUInteger))objc_msgSend)(
                cls, S("dataWithLength:"), 2 * sizeof(id)));
        if (jobData && responds(jobData, "mutableBytes"))
            job = (id *)M(jobData, "mutableBytes");
    }
    if (saveQ && job) {
        job[0] = retain(d); job[1] = retain(path);
        dispatch_async_f(saveQ, jobData, savePrefsWork);
    } else {
        if (jobData) MV(jobData, "release");
        if (responds(d, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                d, S("writeToFile:atomically:"), path, YES);
    }
}

// version compare: numeric components, empty parts skipped so
// "v1.0.7" == "1.0.7" and "1.0.5 (6)" parses as 1.0.5 build 6.
// returns 1 if a>b, -1 if a<b
// Pure-C version parsing. The old path went through
// NSCharacterSet splitting + NSRange struct returns via
// objc_msgSend; on device that mis-parsed "v1.0.7(8)" vs
// "1.0.5(6)" (both read correctly in diagnostics) into
// compare <= 0, so state stayed 1 (up to date) and the
// update count stayed 0. Parsing UTF8 bytes directly has
// no ABI surface at all.
// Extract integer runs from s[0..end) into nums; returns count.
static int parseNums(const char *s, long end, long *nums, int max) {
    int n = 0;
    if (!s) return 0;
    long i = 0;
    while (s[i] && (end < 0 || i < end)) {
        if (s[i] >= '0' && s[i] <= '9') {
            long v = 0;
            while (s[i] >= '0' && s[i] <= '9' && (end < 0 || i < end)) {
                if (v < 100000000L) v = v * 10 + (s[i] - '0');
                i++;
            }
            if (n < max) nums[n++] = v;
        } else i++;
    }
    return n;
}
static const char *utf8Of(id o) {
    id t = o ? asString(o) : NULL;
    if (!t || !responds(t, "UTF8String")) return NULL;
    return ((const char *(*)(id, SEL))objc_msgSend)(t, S("UTF8String"));
}
// Some source generators put a git commit hash where a version is
// expected (e.g. versions[].version = "1124a91c13ed..."). parseNums
// reads that as [1124, 91, 13, ...], which beats any real version,
// so the card showed "21.49.5 -> 1124a91c13ed..." as an update.
// A plausible version is short dotted numbers ("21.49.5", "v1.0.7",
// "1.0.5 (6)", "2.0b1", "1.0-beta"); a long hex run, or letters
// glued to digits with no dot before them, is a hash, not a version.
static BOOL isPlausibleVersion(id o) {
    const char *s = utf8Of(o);
    if (!s) return NO;
    while (*s == ' ' || *s == '\t') s++;
    if ((*s == 'v' || *s == 'V') && s[1] >= '0' && s[1] <= '9') s++;
    long len = 0;
    while (s[len] && s[len] != ' ' && s[len] != '\t' && s[len] != '(') len++;
    if (len == 0 || len > 32) return NO;
    // Whole token is a long hex string with letters: commit hash.
    if (len >= 12) {
        BOOL hex = YES, hasLetter = NO;
        for (long i = 0; i < len; i++) {
            char c = s[i];
            if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
                hasLetter = YES;
            else if (!(c >= '0' && c <= '9')) { hex = NO; break; }
        }
        if (hex && hasLetter) return NO;
    }
    if (!(s[0] >= '0' && s[0] <= '9')) return NO;
    BOOL sawDot = NO;
    long compLen = 0; // digits in current numeric component
    for (long i = 0; i < len; i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            if (++compLen > 9) return NO; // timestamp/hash chunk
        } else if (c == '.' || c == '_') {
            if (compLen == 0) return NO; // ".." or leading dot
            sawDot = YES; compLen = 0;
        } else if (c == '-' || c == '+') {
            // Pre-release/build suffix: "1.0-beta", "1.0+build".
            // Reject a long hex suffix (version+hash) as a whole;
            // the plain version elsewhere in the record wins.
            long suf = len - i - 1;
            if (compLen == 0 || suf == 0) return NO;
            if (suf >= 12) {
                BOOL hex = YES, hasLetter = NO;
                for (long j = i + 1; j < len; j++) {
                    char d = s[j];
                    if ((d >= 'a' && d <= 'f') || (d >= 'A' && d <= 'F'))
                        hasLetter = YES;
                    else if (!(d >= '0' && d <= '9')) { hex = NO; break; }
                }
                if (hex && hasLetter) return NO;
            }
            return YES;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            // Letter suffix only after a dotted version ("2.0b1");
            // digits-then-letters with no dot is a hash fragment.
            if (!sawDot || compLen == 0) return NO;
            if (len - i > 6) return NO;
            for (long j = i; j < len; j++) {
                char d = s[j];
                if (!((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') ||
                      (d >= '0' && d <= '9') || d == '.'))
                    return NO;
            }
            return YES;
        } else return NO;
    }
    return compLen > 0;
}
// Build numbers: short numeric/dotted, never a hash.
static BOOL isPlausibleBuild(id o) {
    const char *s = utf8Of(o);
    if (!s) return NO;
    while (*s == ' ' || *s == '\t') s++;
    long len = 0;
    while (s[len] && s[len] != ' ' && s[len] != '\t' && s[len] != '(') len++;
    if (len == 0 || len > 20) return NO;
    if (len >= 12) {
        BOOL hex = YES, hasLetter = NO;
        for (long i = 0; i < len; i++) {
            char c = s[i];
            if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
                hasLetter = YES;
            else if (!(c >= '0' && c <= '9')) { hex = NO; break; }
        }
        if (hex && hasLetter) return NO;
    }
    // Dotted build must look like a version; plain build is digits
    // (allow a short letter suffix like "41a" only when short).
    for (long i = 0; i < len; i++) {
        char c = s[i];
        if ((c >= '0' && c <= '9') || c == '.' || c == '_') continue;
        if (((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) &&
            i > 0 && len <= 10)
            continue;
        return NO;
    }
    return s[0] >= '0' && s[0] <= '9';
}
static BOOL versionHasDot(id o) {
    const char *s = utf8Of(o);
    if (!s) return NO;
    for (long i = 0; s[i] && s[i] != ' ' && s[i] != '('; i++)
        if (s[i] == '.') return YES;
    return NO;
}
static NSInteger compareNumArrays(long *a, int na, long *b, int nb) {
    int n = na > nb ? na : nb;
    for (int i = 0; i < n; i++) {
        long va = i < na ? a[i] : 0;
        long vb = i < nb ? b[i] : 0;
        if (va != vb) return va > vb ? 1 : -1;
    }
    return 0;
}
// returns 1 if a>b, -1 if a<b, 0 if equal (all integer runs)
static NSInteger compareVersions(id a, id b) {
    long na_[16], nb_[16];
    int na = parseNums(utf8Of(a), -1, na_, 16);
    int nb = parseNums(utf8Of(b), -1, nb_, 16);
    return compareNumArrays(na_, na, nb_, nb);
}
// NSNotFound is NSIntegerMax, NOT (NSUInteger)-1. The old checks
// compared against -1, so a missing "(" passed the guard and
// substringFromIndex:NSNotFound+1 crashed (index 9223372036854775808).
#define NS_NOT_FOUND ((NSUInteger)9223372036854775807ULL)
typedef struct { NSUInteger location; NSUInteger length; } Range_;
static NSUInteger strLen(id t) {
    return (t && responds(t, "length"))
        ? ((NSUInteger (*)(id, SEL))objc_msgSend)(t, S("length")) : 0;
}
// Bounds-checked substrings: out-of-range index returns the string
// unchanged (From) or empty (To at 0), never throws.
static id safeSubstringFrom(id t, NSUInteger idx) {
    if (!t || idx == NS_NOT_FOUND || idx > strLen(t) ||
        !responds(t, "substringFromIndex:"))
        return t;
    return ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
        t, S("substringFromIndex:"), idx);
}
static id safeSubstringTo(id t, NSUInteger idx) {
    if (!t || idx == NS_NOT_FOUND || idx > strLen(t) ||
        !responds(t, "substringToIndex:"))
        return t;
    return ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
        t, S("substringToIndex:"), idx);
}
// Split "1.0.5 (6)" / "v1.0.7" into version part; build from "(n)"
// suffix when present. Pure C on UTF8 bytes (see above).
static id versionPartOf(id str, id *buildOut) {
    if (buildOut) *buildOut = NULL;
    const char *s = utf8Of(str);
    if (!s) return nsstr("");
    long len = 0; while (s[len]) len++;
    long end = len;
    for (long i = 0; i < len; i++) if (s[i] == '(') { end = i; break; }
    if (buildOut && end < len) {
        long bn[4];
        if (parseNums(s + end + 1, -1, bn, 4) > 0) {
            char buf[32]; int pos = 0; long v = bn[0];
            char tmp[32]; int tn = 0;
            if (v == 0) tmp[tn++] = '0';
            while (v > 0) { tmp[tn++] = (char)('0' + v % 10); v /= 10; }
            while (tn > 0) buf[pos++] = tmp[--tn];
            buf[pos] = 0;
            *buildOut = nsstr(buf);
        }
    }
    long start = 0;
    while (start < end && !(s[start] >= '0' && s[start] <= '9')) start++;
    long stop = start;
    while (stop < end && s[stop] != ' ' && s[stop] != '	') stop++;
    if (start >= stop) return nsstr("");
    char buf[128]; long n = stop - start;
    if (n > 120) n = 120;
    for (long i = 0; i < n; i++) buf[i] = s[start + i];
    buf[n] = 0;
    return nsstr(buf);
}
// Compare (version, build) tuples: latest vs installed.
// Returns >0 iff latest is newer. Build only breaks version
// ties, and only when both sides actually have a build number.
static NSInteger compareVersionBuild(id lv, id lb, id iv, id ib) {
    const char *ls = utf8Of(lv), *is = utf8Of(iv);
    long lEnd = -1, iEnd = -1;
    long lBuild = -1, iBuild = -1;
    if (ls) for (long i = 0; ls[i]; i++) if (ls[i] == '(') {
        lEnd = i; long bn[4];
        if (parseNums(ls + i + 1, -1, bn, 4) > 0) lBuild = bn[0];
        break;
    }
    if (is) for (long i = 0; is[i]; i++) if (is[i] == '(') {
        iEnd = i; long bn[4];
        if (parseNums(is + i + 1, -1, bn, 4) > 0) iBuild = bn[0];
        break;
    }
    if (lBuild < 0) { long bn[4];
        if (parseNums(utf8Of(lb), -1, bn, 4) > 0) lBuild = bn[0]; }
    if (iBuild < 0) { long bn[4];
        if (parseNums(utf8Of(ib), -1, bn, 4) > 0) iBuild = bn[0]; }
    long ln[16], in_[16];
    int lnn = parseNums(ls, lEnd, ln, 16);
    int inn = parseNums(is, iEnd, in_, 16);
    NSInteger c = compareNumArrays(ln, lnn, in_, inn);
    if (c != 0) return c;
    if (lBuild >= 0 && iBuild >= 0 && lBuild != iBuild)
        return lBuild > iBuild ? 1 : -1;
    return 0;
}
// app update state: 0 not installed, 1 up to date, 2 update,
// 3 ignored this version, 4 permanently ignored (never remind),
// 5 newer version exists but the source itself marks its
// download link broken (HTTP 404) with no backup link: not a
// real downloadable update, never count/remind it as one.
// cached in the record ("state") after first compute; ignore changes
// clear it via recomputeCounts.
static BOOL nonEmptyStr(id v);
static NSInteger appStateRaw(id app) {
    id installed = dictGet(app, "installedVersion");
    if (!installed) installed = dictGet(app, "installed");
    if (!installed || (responds(installed, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(installed, S("length")) == 0))
        return 0;
    id latest = dictGet(app, "version");
    // A hash in the latest (or installed) slot is not a version:
    // never count it as an update (cached records included).
    if (!isPlausibleVersion(installed)) return 1;
    if (!isPlausibleVersion(latest)) {
        // Hash-version app with no real version anywhere: only a
        // plain build number on BOTH sides can prove an update.
        // Date/hash alone proves nothing (installed build unknown),
        // so without both builds stay silent, never guess.
        id lb = dictGet(app, "build");
        id ib = dictGet(app, "installedBuild");
        if (!isPlausibleBuild(lb) || !isPlausibleBuild(ib) ||
            versionHasDot(lb) || versionHasDot(ib))
            return 1;
        long ln[4], in_[4];
        if (parseNums(utf8Of(lb), -1, ln, 4) == 0 ||
            parseNums(utf8Of(ib), -1, in_, 4) == 0 || ln[0] <= in_[0])
            return 1;
        id bundle2 = dictGet(app, "bundle");
        if (bundle2 && gIgnoredForever &&
            M1(gIgnoredForever, "objectForKey:", bundle2)) return 4;
        id ig2 = (gIgnored && bundle2)
            ? M1(gIgnored, "objectForKey:", bundle2) : NULL;
        if (ig2 && compareVersions(lb, ig2) <= 0) return 3;
        if (nonEmptyStr(dictGet(app, "linkBroken"))) return 5;
        return 2;
    }
    if (compareVersionBuild(latest, dictGet(app, "build"),
                            installed, dictGet(app, "installedBuild")) <= 0)
        return 1;
    id bundle = dictGet(app, "bundle");
    if (bundle && gIgnoredForever &&
        M1(gIgnoredForever, "objectForKey:", bundle)) return 4;
    id ig = (gIgnored && bundle) ? M1(gIgnored, "objectForKey:", bundle) : NULL;
    if (ig && compareVersions(latest, ig) <= 0) return 3;
    if (nonEmptyStr(dictGet(app, "linkBroken"))) return 5;
    return 2;
}
static NSInteger appState(id app) {
    // No cached state: a stale cached 1 hid real updates even
    // after current/latest were re-read correctly. Pure-C
    // compare is cheap enough to compute every time.
    return appStateRaw(app);
}
// Recompute update total + per-source badges once (not per card/refresh).
static void recomputeCounts(void) {
    if (MCount(gApps) == 0) return; // partial counts beat showing 0
    NSInteger total = 0;
    NSInteger matched = 0;
    id perSource = newDict();
    id seenBundles = newDict();
    id seenMatched = newDict();
    for (NSUInteger i = 0; i < MCount(gApps); i++) {
        id a = MAt(gApps, i);
        if (dictGet(a, "state")) MV1(a, "removeObjectForKey:", nsstr("state"));
        NSInteger st = appState(a);
        if (st != 0) { // matched an installed app (diagnostics)
            id mb = dictGet(a, "bundle");
            if (!mb || !M1(seenMatched, "objectForKey:", mb)) {
                matched++;
                if (mb && responds(seenMatched, "setObject:forKey:"))
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        seenMatched, S("setObject:forKey:"), nsstr("1"), mb);
            }
        }
        if (st != 2) continue;
        // same IPA in several sources counts once
        id bundle = dictGet(a, "bundle");
        if (bundle && M1(seenBundles, "objectForKey:", bundle)) continue;
        if (bundle && responds(seenBundles, "setObject:forKey:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(
                seenBundles, S("setObject:forKey:"), nsstr("1"), bundle);
        total++;
        id src = dictGet(a, "source");
        if (!src) continue;
        id cur = M1(perSource, "objectForKey:", src);
        NSInteger n = cur ? ((NSInteger (*)(id, SEL))objc_msgSend)(cur, S("integerValue")) + 1 : 1;
        id numCls = CLS("NSNumber");
        if (numCls && responds(numCls, "numberWithInteger:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(perSource,
                S("setObject:forKey:"),
                ((id (*)(id, SEL, NSInteger))objc_msgSend)(numCls, S("numberWithInteger:"), n),
                src);
    }
    gCachedUpdateCount = total;
    gMatchedCount = matched;
    for (NSUInteger i = 0; i < MCount(gSources); i++) {
        id sd = MAt(gSources, i);
        id n = M1(perSource, "objectForKey:", dictGet(sd, "name"));
        if (n) dictSet(sd, "updates", n);
        else if (dictGet(sd, "updates")) MV1(sd, "removeObjectForKey:", nsstr("updates"));
    }
    gDataVersion++;
    if (gAppsLoadedAll) savePrefs(); // don't persist a partial count
}
static NSInteger updateCount(void) {
    // Before all apps load, show last session's cached count (-1 = unknown).
    return gCachedUpdateCount;
}
// After ignore/unignore: refresh states immediately. When all apps are
// loaded recompute exactly; otherwise adjust the cached total/badge by
// the delta so the pill is right without parsing every source.
static void afterIgnoreChanged(id app, NSInteger wasState) {
    for (NSUInteger i = 0; i < MCount(gApps); i++) {
        id a = MAt(gApps, i);
        if (dictGet(a, "state")) MV1(a, "removeObjectForKey:", nsstr("state"));
    }
    // Retained records are the full list in practice (654 apps):
    // recompute exactly so pill + source badges update at once,
    // even mid-manual-refresh when gAppsLoadedAll was reset.
    if (MCount(gApps) > 0) { recomputeCounts(); return; } // callers savePrefs
    NSInteger nowState = app ? appState(app) : wasState;
    NSInteger delta = (nowState == 2 ? 1 : 0) - (wasState == 2 ? 1 : 0);
    if (delta != 0) {
        if (gCachedUpdateCount > 0 || delta > 0) {
            gCachedUpdateCount += delta;
            if (gCachedUpdateCount < 0) gCachedUpdateCount = 0;
        }
        id src = app ? dictGet(app, "source") : NULL;
        for (NSUInteger i = 0; src && i < MCount(gSources); i++) {
            id sd = MAt(gSources, i);
            id nm = dictGet(sd, "name");
            if (!nm || !((BOOL (*)(id, SEL, id))objc_msgSend)(
                    nm, S("isEqualToString:"), src)) continue;
            id cur = dictGet(sd, "updates");
            NSInteger n = (cur ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                cur, S("integerValue")) : 0) + delta;
            if (n > 0) {
                id numCls = CLS("NSNumber");
                if (numCls && responds(numCls, "numberWithInteger:"))
                    dictSet(sd, "updates", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                        numCls, S("numberWithInteger:"), n));
            } else if (cur) MV1(sd, "removeObjectForKey:", nsstr("updates"));
            break;
        }
    }
    gDataVersion++;
    savePrefs();
}

// ---- data loading ----
// Installed map bundleID -> version, from LCSVStore.installed when
// present, else Documents/Applications/*/Info.plist.
// Map values are dicts {version, build, display}; keys are lowercased
// bundle IDs plus "name:<lowercase display name>" fallbacks, because a
// guest app's bundle ID in the container can differ from the source's.
// Normalized name fallback key: "name:" + lowercase, spaces/punct
// stripped, so "Reloc" / "Reloc " / folder names line up.
static id nameKeyOf(id name) {
    id t = name ? asString(name) : NULL;
    if (!t) return NULL;
    if (responds(t, "lowercaseString")) t = M(t, "lowercaseString");
    const char *strip[4] = {" ", "-", "_", "."};
    for (int i = 0; i < 4; i++) {
        if (responds(t, "stringByReplacingOccurrencesOfString:withString:"))
            t = ((id (*)(id, SEL, id, id))objc_msgSend)(t,
                S("stringByReplacingOccurrencesOfString:withString:"),
                nsstr(strip[i]), nsstr(""));
    }
    return M1(nsstr("name:"), "stringByAppendingString:", t);
}
// Priority: 1 = LCSVStore.installed, 2 = disk Info.plist scan.
// Disk is ground truth: a store entry echoing the latest version
// (current == latest) must never mask a real update, so a disk
// entry replaces a store entry unconditionally, and a store entry
// never replaces a disk entry. Within one priority, keep the
// LOWER version (duplicate copies: the older copy is the update).
static void installedMapPutP(id map, id key, id ver, id build, id display,
                             NSInteger prio) {
    if (!map || !key || !ver) return;
    id v = asString(ver);
    // never let an empty version poison the map: a store entry with
    // blank version used to block the disk entry (first writer wins)
    // and every app then read as not installed / no updates.
    if (!v || strLen(v) == 0) return;
    id k = asString(key);
    if (!k || strLen(k) == 0) return;
    if (responds(k, "lowercaseString")) k = M(k, "lowercaseString");
    id existing = M1(map, "objectForKey:", k);
    if (existing) {
        id ep = dictGet(existing, "prio");
        NSInteger ePrio = (ep && responds(ep, "integerValue"))
            ? ((NSInteger (*)(id, SEL))objc_msgSend)(ep, S("integerValue")) : 1;
        if (prio < ePrio) return; // store never overrides disk
        if (prio == ePrio) {
            id ev = dictGet(existing, "version");
            if (ev && strLen(asString(ev)) > 0 &&
                compareVersionBuild(v, build, ev,
                                    dictGet(existing, "build")) >= 0)
                return;
        }
        // prio > ePrio: disk replaces store outright
    }
    id d = newDict();
    dictSet(d, "version", asString(ver));
    dictSet(d, "build", build ? asString(build) : nsstr(""));
    dictSet(d, "display", display ? asString(display) : asString(ver));
    dictSet(d, "origin", nsstr(prio >= 2 ? "disk" : "store"));
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithInteger:"))
        dictSet(d, "prio", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), prio));
    if (responds(map, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(map, S("setObject:forKey:"), d, k);
}
static void installedMapPut(id map, id key, id ver, id build, id display) {
    installedMapPutP(map, key, ver, build, display, 1);
}
static void installedPutValue(id map, id k, id v) {
    if (!v) return;
    if (isKind(v, "NSString")) {
        id b = NULL; id ver = versionPartOf(v, &b);
        installedMapPut(map, k, ver, b, v);
        return;
    }
    // LCSVInstalledVersion {version, build, displayVersion, bundleURL}
    // or a plain NSDictionary with the same keys.
    id ver = asString(M(v, "version"));
    if (!ver) ver = asString(dictGet(v, "version"));
    id build = asString(M(v, "build"));
    if (!build) build = asString(dictGet(v, "build"));
    id display = asString(M(v, "displayVersion"));
    if (!display) display = asString(dictGet(v, "displayVersion"));
    if ((!ver || strLen(ver) == 0) && display) {
        id b = NULL; ver = versionPartOf(display, &b);
        if (!build) build = b;
    }
    if (!k) { // array form: derive key from bundleURL folder name
        id url = M(v, "bundleURL");
        id last = url ? M(url, "lastPathComponent") : NULL;
        if (last && responds(last, "stringByDeletingPathExtension"))
            k = nameKeyOf(M(last, "stringByDeletingPathExtension"));
    }
    installedMapPut(map, k, ver, build, display);
}
static id installedMapFromStore(id store) {
    id map = newDict();
    id installed = store ? M(store, "installed") : NULL;
    if (installed && isKind(installed, "NSDictionary")) {
        id keys = M(installed, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            installedPutValue(map, k, M1(installed, "objectForKey:", k));
        }
    } else if (installed && isKind(installed, "NSArray")) {
        for (NSUInteger i = 0; i < MCount(installed); i++)
            installedPutValue(map, NULL, MAt(installed, i));
    }
    return map;
}
// Distinct installed apps in the map (bundle keys, not name: keys).
static NSInteger countInstalled(id map) {
    NSInteger n = 0;
    id keys = map ? M(map, "allKeys") : NULL;
    for (NSUInteger i = 0; i < MCount(keys); i++) {
        id k = asString(MAt(keys, i));
        if (k && responds(k, "hasPrefix:") &&
            !((BOOL (*)(id, SEL, id))objc_msgSend)(k, S("hasPrefix:"), nsstr("name:")))
            n++;
    }
    return n;
}
static void scanInstalledDir(id map, id appsDir) {
    id entries = dirEntries(appsDir);
    id dictCls = CLS("NSDictionary");
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        // guest folders are usually *.app, but some hosts store them
        // as plain folders containing Info.plist/LCAppInfo.plist
        if (!hasSuffix(e, ".app") &&
            !fileExists(pathJoin(M1(appsDir, "stringByAppendingPathComponent:", e), "Info.plist")) &&
            !fileExists(pathJoin(M1(appsDir, "stringByAppendingPathComponent:", e), "LCAppInfo.plist")))
            continue;
        id appPath = M1(appsDir, "stringByAppendingPathComponent:", e);
        id info = NULL, lcInfo = NULL;
        const char *plists[2] = {"Info.plist", "LCAppInfo.plist"};
        for (int t = 0; t < 2; t++) {
            id plist = pathJoin(appPath, plists[t]);
            id d = (dictCls && plist && responds(dictCls, "dictionaryWithContentsOfFile:"))
                ? ((id (*)(id, SEL, id))objc_msgSend)(dictCls, S("dictionaryWithContentsOfFile:"), plist)
                : NULL;
            if (t == 0) info = d; else lcInfo = d;
        }
        if (!info) { // nested bundle: <folder>.app/<inner>.app/Info.plist
            id inner = dirEntries(appPath);
            for (NSUInteger j = 0; j < MCount(inner) && !info; j++) {
                id f = MAt(inner, j);
                if (!hasSuffix(f, ".app")) continue;
                id plist = pathJoin(M1(appPath, "stringByAppendingPathComponent:", f),
                                    "Info.plist");
                info = (dictCls && plist && responds(dictCls, "dictionaryWithContentsOfFile:"))
                    ? ((id (*)(id, SEL, id))objc_msgSend)(
                        dictCls, S("dictionaryWithContentsOfFile:"), plist)
                    : NULL;
            }
        }
        if (!info && !lcInfo) continue;
        id ver = asString(dictGet(info, "CFBundleShortVersionString"));
        if (!ver) ver = asString(dictGet(lcInfo, "CFBundleShortVersionString"));
        id build = asString(dictGet(info, "CFBundleVersion"));
        if (!build) build = asString(dictGet(lcInfo, "CFBundleVersion"));
        if (!ver) ver = build;
        if (!ver) continue;
        id display = ver;
        if (build && !strEq(build, "0") &&
            !((BOOL (*)(id, SEL, id))objc_msgSend)(build, S("isEqualToString:"), ver))
            display = M1(M1(M1(ver, "stringByAppendingString:", nsstr(" (")),
                            "stringByAppendingString:", build),
                         "stringByAppendingString:", nsstr(")"));
        // original bundle ID lives in LCAppInfo; the original plugin
        // reads LCOrignalBundleIdentifier (sic) — try every spelling
        installedMapPutP(map, dictGet(lcInfo, "LCOrignalBundleIdentifier"), ver, build, display, 2);
        installedMapPutP(map, dictGet(lcInfo, "LCOriginalBundleIdentifier"), ver, build, display, 2);
        installedMapPutP(map, dictGet(lcInfo, "LCBundleIdentifier"), ver, build, display, 2);
        installedMapPutP(map, dictGet(info, "CFBundleIdentifier"), ver, build, display, 2);
        installedMapPutP(map, dictGet(lcInfo, "CFBundleIdentifier"), ver, build, display, 2);
        // folder name ("Reloc.app") and display-name fallbacks
        if (responds(e, "stringByDeletingPathExtension"))
            installedMapPutP(map, nameKeyOf(M(e, "stringByDeletingPathExtension")),
                            ver, build, display, 2);
        id dispName = asString(dictGet(info, "CFBundleDisplayName"));
        if (!dispName) dispName = asString(dictGet(info, "CFBundleName"));
        if (dispName)
            installedMapPutP(map, nameKeyOf(dispName), ver, build, display, 2);
    }
}
// Guest apps may live in Documents/Applications (App grid scans
// there) and/or the app-group container LiveContainer/Applications
// (where LCSourceView scans via LCSharedUtils appGroupPath).
// Scan every candidate; first good writer wins per key.
static void fillInstalledFromDisk(id map) {
    id docs = documentsPath();
    scanInstalledDir(map, pathJoin(docs, "Applications"));
    scanInstalledDir(map, pathJoin(pathJoin(docs, "LiveContainer"), "Applications"));
    id utils = CLS("LCSharedUtils");
    id groupPath = utils ? asString(M(utils, "appGroupPath")) : NULL;
    if (!groupPath) {
        id fm = M(CLS("NSFileManager"), "defaultManager");
        id gid = utils ? asString(M(utils, "appGroupID")) : NULL;
        if (!gid) gid = nsstr("group.com.SideStore.SideStore");
        if (fm && gid && responds(fm, "containerURLForSecurityApplicationGroupIdentifier:"))
            groupPath = asString(M(M1(fm,
                "containerURLForSecurityApplicationGroupIdentifier:", gid), "path"));
    }
    if (groupPath) {
        scanInstalledDir(map, pathJoin(pathJoin(groupPath, "LiveContainer"), "Applications"));
        scanInstalledDir(map, pathJoin(groupPath, "Applications"));
    }
    NSInteger foundInstalled = countInstalled(map);
    if (foundInstalled > gInstalledCount) gInstalledCount = foundInstalled;
}
static id lookupInstalled(id installedMap, id bundle, id name);
// Ordered, de-duplicated download candidates. The first entry is
// the latest version entry's URL; later entries are fallbacks for
// HTTP 404 / dead links (top-level URL is often stale).
static void addDownloadCandidate(id arr, id value) {
    id t = value ? asString(value) : NULL;
    if (!arr || !t || strLen(t) == 0) return;
    id ws = M(CLS("NSCharacterSet"), "whitespaceAndNewlineCharacterSet");
    if (ws && responds(t, "stringByTrimmingCharactersInSet:"))
        t = M1(t, "stringByTrimmingCharactersInSet:", ws);
    if (!t || strLen(t) == 0) return;
    for (NSUInteger i = 0; i < MCount(arr); i++) {
        id old = asString(MAt(arr, i));
        if (old && responds(old, "isEqualToString:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(
                old, S("isEqualToString:"), t))
            return;
    }
    arrAdd(arr, t);
}
static id copyDownloadCandidates(id primary, id candidates) {
    id arr = newArray();
    addDownloadCandidate(arr, primary);
    if (isKind(candidates, "NSArray"))
        for (NSUInteger i = 0; i < MCount(candidates); i++)
            addDownloadCandidate(arr, MAt(candidates, i));
    return arr;
}
static void addAppRecord(id appsOut, id objsOut, id installedMap,
                         id name, id bundle, id version, id build,
                         id icon, id source, id sourceAddress,
                         id download, id downloads,
                         id developer, id summary, id appObj,
                         id linkBroken) {
    if (!name) return;
    id d = newDict();
    dictSet(d, "name", asString(name));
    dictSet(d, "bundle", bundle ? asString(bundle) : nsstr(""));
    // Hash-as-version never enters a record (see isPlausibleVersion).
    dictSet(d, "version", (version && isPlausibleVersion(version))
        ? asString(version) : nsstr(""));
    dictSet(d, "build", (build && isPlausibleBuild(build))
        ? asString(build) : nsstr(""));
    dictSet(d, "icon", icon ? asString(icon) : nsstr(""));
    dictSet(d, "source", source ? asString(source) : nsstr(""));
    // Source JSON address: base for resolving relative downloadURLs
    // ("releases/App.ipa", "/files/App.ipa") at update time. Without
    // it a relative link has no host and every candidate 404s.
    dictSet(d, "sourceAddress",
            sourceAddress ? asString(sourceAddress) : nsstr(""));
    id dlCandidates = copyDownloadCandidates(download, downloads);
    dictSet(d, "downloads", dlCandidates);
    dictSet(d, "download", MCount(dlCandidates) > 0
        ? MAt(dlCandidates, 0) : nsstr(""));
    // Always set (empty clears a stale broken mark on re-parse).
    dictSet(d, "linkBroken", linkBroken ? asString(linkBroken) : nsstr(""));
    dictSet(d, "developer", developer ? asString(developer) : nsstr(""));
    dictSet(d, "summary", summary ? asString(summary) : nsstr(""));
    id inst = lookupInstalled(installedMap, bundle, name);
    if (isKind(inst, "NSDictionary")) {
        dictSet(d, "installed", dictGet(inst, "display"));
        dictSet(d, "installedVersion", dictGet(inst, "version"));
        dictSet(d, "installedBuild", dictGet(inst, "build"));
        dictSet(d, "installedOrigin", dictGet(inst, "origin"));
    } else {
        dictSet(d, "installed", inst ? asString(inst) : nsstr(""));
        dictSet(d, "installedBuild", nsstr(""));
    }
    arrAdd(appsOut, d);
    arrAdd(objsOut, appObj ? appObj : M(CLS("NSNull"), "null"));
}

// Re-match every retained app record against a fresh installed map.
// Records fetched while the installed scan was empty used to stay
// "not installed" forever (Reloc update never showed).
static id lookupInstalled(id installedMap, id bundle, id name) {
    if (!installedMap) return NULL;
    id b = bundle ? asString(bundle) : NULL;
    if (b && responds(b, "lowercaseString")) b = M(b, "lowercaseString");
    id nameKey = name ? nameKeyOf(name) : NULL;
    id bDot = (b && strLen(b) > 0)
        ? M1(b, "stringByAppendingString:", nsstr(".")) : NULL;
    // Collect EVERY candidate (exact bundle, suffix/prefix bundle,
    // name fallback) and keep the LOWEST installed version. The old
    // first-hit order let a high store echo under the exact bundle
    // key mask the real older disk copy filed under the original
    // bundle ID / folder name (current read == latest, update 0).
    id best = NULL;
    static id cachedMap = NULL, cachedKeys = NULL;
    static NSUInteger cachedCount = 0;
    NSUInteger mapCount = MCount(installedMap);
    if (cachedMap != installedMap || cachedCount != mapCount) {
        if (cachedKeys) MV(cachedKeys, "release");
        cachedKeys = retain(M(installedMap, "allKeys"));
        cachedMap = installedMap;
        cachedCount = mapCount;
    }
    id keys = cachedKeys;
    for (NSUInteger i = 0; i < MCount(keys); i++) {
        id k = asString(MAt(keys, i));
        if (!k || !responds(k, "hasPrefix:")) continue;
        BOOL isName = ((BOOL (*)(id, SEL, id))objc_msgSend)(
            k, S("hasPrefix:"), nsstr("name:"));
        BOOL hit = NO;
        if (isName) {
            hit = nameKey && ((BOOL (*)(id, SEL, id))objc_msgSend)(
                k, S("isEqualToString:"), nameKey);
        } else if (b && strLen(b) > 0) {
            if (((BOOL (*)(id, SEL, id))objc_msgSend)(
                    k, S("isEqualToString:"), b)) hit = YES;
            else {
                id kDot = M1(k, "stringByAppendingString:", nsstr("."));
                hit = ((BOOL (*)(id, SEL, id))objc_msgSend)(
                          k, S("hasPrefix:"), bDot) ||
                      ((BOOL (*)(id, SEL, id))objc_msgSend)(
                          b, S("hasPrefix:"), kDot);
            }
        }
        if (!hit) continue;
        id cand = M1(installedMap, "objectForKey:", k);
        if (!isKind(cand, "NSDictionary")) continue;
        if (!best || compareVersionBuild(dictGet(cand, "version"),
                dictGet(cand, "build"), dictGet(best, "version"),
                dictGet(best, "build")) < 0)
            best = cand;
    }
    return best;
}
static void refreshInstalledFields(void) {
    if (MCount(gApps) == 0) return;
    // Disk first (ground truth), then store fills gaps only:
    // installedMapPutP priority makes store unable to override disk.
    id map = newDict();
    fillInstalledFromDisk(map);
    id storeMap = installedMapFromStore(storeShared());
    id skeys = M(storeMap, "allKeys");
    for (NSUInteger i = 0; i < MCount(skeys); i++) {
        id k = MAt(skeys, i);
        id v = M1(storeMap, "objectForKey:", k);
        if (isKind(v, "NSDictionary"))
            installedMapPutP(map, k, dictGet(v, "version"),
                             dictGet(v, "build"), dictGet(v, "display"), 1);
    }
    for (NSUInteger i = 0; i < MCount(gApps); i++) {
        id a = MAt(gApps, i);
        id inst = lookupInstalled(map, dictGet(a, "bundle"), dictGet(a, "name"));
        if (isKind(inst, "NSDictionary")) {
            dictSet(a, "installed", dictGet(inst, "display"));
            dictSet(a, "installedVersion", dictGet(inst, "version"));
            dictSet(a, "installedBuild", dictGet(inst, "build"));
            dictSet(a, "installedOrigin", dictGet(inst, "origin"));
        } else {
            // No match in a fresh scan: drop stale cached installed
            // fields instead of trusting them (a poisoned cache
            // entry with current == latest hid updates forever).
            const char *ik[4] = {"installed", "installedVersion",
                                 "installedBuild", "installedOrigin"};
            for (int t = 0; t < 4; t++)
                if (dictGet(a, ik[t]))
                    MV1(a, "removeObjectForKey:", nsstr(ik[t]));
        }
        if (dictGet(a, "state")) MV1(a, "removeObjectForKey:", nsstr("state"));
    }
    recomputeCounts();
}
// Merge freshly parsed records into retained ones by source+bundle+
// name; never replace richer retained data with an empty/partial
// parse (that emptied the source page and updates list).
static BOOL nonEmptyStr(id v);
static void mergeAppRecords(id appsIn, id objsIn) {
    if (MCount(appsIn) == 0) return;
    id merged = retain(newArray());
    id mergedObjs = retain(newArray());
    id indexByKey = newDict();
    for (NSUInteger i = 0; i < MCount(gApps); i++) {
        id a = MAt(gApps, i);
        arrAdd(merged, a);
        arrAdd(mergedObjs, (gAppObjs && i < MCount(gAppObjs))
            ? MAt(gAppObjs, i) : M(CLS("NSNull"), "null"));
        id key = M1(M1(dictGet(a, "source") ? dictGet(a, "source") : nsstr(""),
                       "stringByAppendingString:", nsstr("|")),
                    "stringByAppendingString:",
                    dictGet(a, "bundle") ? dictGet(a, "bundle") : dictGet(a, "name"));
        id numCls = CLS("NSNumber");
        if (key && numCls && responds(numCls, "numberWithInteger:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(indexByKey,
                S("setObject:forKey:"),
                ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), (NSInteger)i), key);
    }
    for (NSUInteger i = 0; i < MCount(appsIn); i++) {
        id a = MAt(appsIn, i);
        id key = M1(M1(dictGet(a, "source") ? dictGet(a, "source") : nsstr(""),
                       "stringByAppendingString:", nsstr("|")),
                    "stringByAppendingString:",
                    dictGet(a, "bundle") ? dictGet(a, "bundle") : dictGet(a, "name"));
        id at = key ? M1(indexByKey, "objectForKey:", key) : NULL;
        id obj = (objsIn && i < MCount(objsIn)) ? MAt(objsIn, i)
                                                : M(CLS("NSNull"), "null");
        if (at && responds(at, "integerValue") &&
            responds(merged, "replaceObjectAtIndex:withObject:")) {
            NSUInteger idx = (NSUInteger)((NSInteger (*)(id, SEL))objc_msgSend)(
                at, S("integerValue"));
            // Never downgrade: a stale/partial re-parse (old top-level
            // version, empty versions) must not replace a newer latest
            // already retained, nor drop installed fields.
            id oldRec = idx < MCount(merged) ? MAt(merged, idx) : NULL;
            if (oldRec) {
                // A retained hash "version" must not outrank a real
                // version from a fresh parse (its digit runs compare
                // huge); a real retained version still never
                // downgrades to a hash/empty re-parse.
                BOOL oldOk = isPlausibleVersion(dictGet(oldRec, "version"));
                BOOL newOk = isPlausibleVersion(dictGet(a, "version"));
                if (!newOk && !oldOk) {
                    dictSet(a, "version", nsstr(""));
                    if (!isPlausibleBuild(dictGet(a, "build")))
                        dictSet(a, "build", nsstr(""));
                } else if (oldOk && (!newOk ||
                        compareVersionBuild(dictGet(oldRec, "version"),
                        dictGet(oldRec, "build"), dictGet(a, "version"),
                        dictGet(a, "build")) > 0)) {
                    dictSet(a, "version", dictGet(oldRec, "version"));
                    dictSet(a, "build", dictGet(oldRec, "build"));
                    // Retained version is newer: its URL stays first,
                    // fresh URLs remain 404 fallbacks only.
                    id mergedDl = copyDownloadCandidates(
                        dictGet(oldRec, "download"),
                        dictGet(oldRec, "downloads"));
                    id freshDl = dictGet(a, "downloads");
                    if (isKind(freshDl, "NSArray"))
                        for (NSUInteger di = 0; di < MCount(freshDl); di++)
                            addDownloadCandidate(mergedDl, MAt(freshDl, di));
                    addDownloadCandidate(mergedDl, dictGet(a, "download"));
                    dictSet(a, "downloads", mergedDl);
                    dictSet(a, "download", MCount(mergedDl) > 0
                        ? MAt(mergedDl, 0) : nsstr(""));
                } else {
                    // Fresh parse wins (incl. equal version): its
                    // latest-entry URL stays first; retained URLs
                    // (possibly the stale top-level one) are only
                    // fallbacks, never the primary again.
                    id mergedDl = copyDownloadCandidates(
                        dictGet(a, "download"), dictGet(a, "downloads"));
                    id oldDl = dictGet(oldRec, "downloads");
                    if (isKind(oldDl, "NSArray"))
                        for (NSUInteger di = 0; di < MCount(oldDl); di++)
                            addDownloadCandidate(mergedDl, MAt(oldDl, di));
                    addDownloadCandidate(mergedDl,
                                         dictGet(oldRec, "download"));
                    dictSet(a, "downloads", mergedDl);
                    dictSet(a, "download", MCount(mergedDl) > 0
                        ? MAt(mergedDl, 0) : nsstr(""));
                }
                if (!nonEmptyStr(dictGet(a, "sourceAddress")) &&
                    nonEmptyStr(dictGet(oldRec, "sourceAddress")))
                    dictSet(a, "sourceAddress",
                            dictGet(oldRec, "sourceAddress"));
                if (!nonEmptyStr(dictGet(a, "installedVersion")) &&
                    nonEmptyStr(dictGet(oldRec, "installedVersion"))) {
                    dictSet(a, "installed", dictGet(oldRec, "installed"));
                    dictSet(a, "installedVersion",
                            dictGet(oldRec, "installedVersion"));
                    dictSet(a, "installedBuild",
                            dictGet(oldRec, "installedBuild"));
                }
            }
            ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                merged, S("replaceObjectAtIndex:withObject:"), idx, a);
            if (obj && !isKind(obj, "NSNull") &&
                responds(mergedObjs, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                    mergedObjs, S("replaceObjectAtIndex:withObject:"), idx, obj);
        } else {
            arrAdd(merged, a);
            arrAdd(mergedObjs, obj);
        }
    }
    if (gApps) MV(gApps, "release");
    if (gAppObjs) MV(gAppObjs, "release");
    gApps = merged; gAppObjs = mergedObjs;
}

// AltStore/SideStore app version fields vary by source generator:
// top-level version/buildVersion (deprecated), versions[0].version/
// buildVersion (current), or latestVersion/appVersion/versionString
// aliases; build may be build/buildNumber/versionCode. Values may be
// numbers. Never leave version empty when any of these is present.
static BOOL nonEmptyStr(id v) {
    id t = v ? asString(v) : NULL;
    return t && strLen(t) > 0;
}
static id firstField(id d, const char **keys, int n) {
    if (!d) return NULL;
    for (int i = 0; i < n; i++) {
        id v = isKind(d, "NSDictionary") ? dictGet(d, keys[i]) : M(d, keys[i]);
        if (nonEmptyStr(v)) return asString(v);
        // nested dict, e.g. latestVersion: {version, buildVersion}
        if (v && isKind(v, "NSDictionary")) {
            id inner = firstField(v, keys, n);
            if (inner) return inner;
        }
    }
    return NULL;
}
// First field (in key order) whose value is a plausible version;
// hash-valued fields are skipped so a normal version in any other
// field wins. Nested dicts handled like firstField.
static id firstVersionField(id d, const char **keys, int n) {
    if (!d) return NULL;
    for (int i = 0; i < n; i++) {
        id v = isKind(d, "NSDictionary") ? dictGet(d, keys[i]) : M(d, keys[i]);
        if (nonEmptyStr(v) && isPlausibleVersion(v)) return asString(v);
        if (v && isKind(v, "NSDictionary")) {
            id inner = firstVersionField(v, keys, n);
            if (inner) return inner;
        }
    }
    return NULL;
}
// Hash-version apps (ryP0 ytkace/Mori): the real version often
// still appears in the download URL (…/v21.50.0/App.ipa,
// App-5.4.1.ipa) or as an explicit "vX.Y.Z" in subtitle/notes.
// Extract only dotted versions; dates and IPs are rejected, and
// text fields require the v prefix so prose numbers never count.
static id extractDottedVersion(id str, BOOL requireV, BOOL skipHost) {
    const char *s = utf8Of(str);
    if (!s) return NULL;
    long start = 0;
    if (skipHost) { // URL: skip scheme + host (may be an IP)
        for (long i = 0; s[i] && s[i+1] && s[i+2]; i++)
            if (s[i] == ':' && s[i+1] == '/' && s[i+2] == '/') {
                start = i + 3;
                while (s[start] && s[start] != '/') start++;
                break;
            }
    }
    id best = NULL;
    for (long i = start; s[i]; i++) {
        BOOL vPre = (s[i] == 'v' || s[i] == 'V') &&
                    s[i+1] >= '0' && s[i+1] <= '9' &&
                    (i == 0 || !((s[i-1] >= 'a' && s[i-1] <= 'z') ||
                                 (s[i-1] >= 'A' && s[i-1] <= 'Z') ||
                                 (s[i-1] >= '0' && s[i-1] <= '9')));
        long j = vPre ? i + 1 : i;
        if (!(s[j] >= '0' && s[j] <= '9')) continue;
        if (requireV && !vPre) continue;
        if (!vPre && j > 0) {
            char p = s[j-1];
            if ((p >= '0' && p <= '9') || p == '.' ||
                (p >= 'a' && p <= 'z') || (p >= 'A' && p <= 'Z'))
                continue; // inside a longer token/hash
        }
        long comps[4]; int nc = 0; long k = j; BOOL ok = YES;
        while (nc < 4) {
            long v = 0; int digits = 0;
            while (s[k] >= '0' && s[k] <= '9') {
                v = v * 10 + (s[k] - '0'); k++;
                if (++digits > 4) { ok = NO; break; }
            }
            if (!ok || digits == 0) { ok = NO; break; }
            comps[nc++] = v;
            if (s[k] == '.' && s[k+1] >= '0' && s[k+1] <= '9') { k++; continue; }
            break;
        }
        if (!ok || nc < 2) continue;
        if (s[k] == '.' && s[k+1] >= '0' && s[k+1] <= '9')
            continue; // 5+ components: not a version
        // Date 2026.12.12 / 2026.1.5 is not a version.
        if (comps[0] >= 2020 && comps[0] <= 2099 && nc >= 3 &&
            comps[1] >= 1 && comps[1] <= 12 &&
            comps[2] >= 1 && comps[2] <= 31)
            continue;
        char buf[40]; long n = k - j;
        if (n > 36) continue;
        for (long t = 0; t < n; t++) buf[t] = s[j + t];
        buf[n] = 0;
        id cand = nsstr(buf);
        if (!isPlausibleVersion(cand)) continue;
        if (!best || compareVersions(cand, best) > 0) best = cand;
        i = k - 1;
    }
    return best;
}
static void collectDownloadFields(id d, const char **keys, int n, id arr) {
    if (!d || !arr) return;
    for (int i = 0; i < n; i++) {
        id v = isKind(d, "NSDictionary") ? dictGet(d, keys[i]) : M(d, keys[i]);
        if (v && isKind(v, "NSDictionary"))
            collectDownloadFields(v, keys, n, arr);
        else
            addDownloadCandidate(arr, v);
    }
}
// Latest version/build plus ordered download candidates.
// Candidate order is the fix for HTTP 404 updates: the downloadURL
// belonging to the LATEST versions[] entry comes first. The old
// code kept the top-level downloadURL whenever the top-level
// version merely equalled the latest entry (the common AltStore
// shape), and that top-level link is frequently stale/dead.
// Remaining entry URLs (newest first) and the top-level URL follow
// as fallbacks for the downloader to retry on 404.
static void appVersionFields(id a, id *verOut, id *buildOut, id *dlOut,
                             id *downloadsOut, id *brokenOut) {
    const char *verKeys[] = {"version", "latestVersion", "appVersion",
        "versionString", "marketplaceVersion", "releaseVersion",
        "marketingVersion", "shortVersion", "versionName",
        "tag", "tagName", "releaseTag"};
    const char *buildKeys[] = {"buildVersion", "build", "buildNumber",
        "versionCode", "buildString"};
    const char *dlKeys[] = {"downloadURL", "downloadUrl", "download",
        "ipaURL", "url", "upstreamAssetURL"};
    id ver = firstVersionField(a, verKeys, 12);
    id buildRaw = firstField(a, buildKeys, 5);
    id build = (buildRaw && isPlausibleBuild(buildRaw)) ? buildRaw : NULL;
    if (!ver && buildRaw && isPlausibleVersion(buildRaw) &&
        versionHasDot(buildRaw)) {
        ver = buildRaw; build = NULL;
    }
    id topVer = ver, topBuild = build;
    id topDownloads = newArray();
    collectDownloadFields(a, dlKeys, 6, topDownloads);
    id buildOnly = build;
    id entries = newArray(); // [{version,build,downloads}] from versions[]
    id versions = isKind(a, "NSDictionary") ? dictGet(a, "versions")
                                            : M(a, "versions");
    if (isKind(versions, "NSArray")) {
        for (NSUInteger vi = 0; vi < MCount(versions); vi++) {
            id entry = MAt(versions, vi);
            if (!entry) continue;
            id ev = NULL, eb = NULL;
            id entryDownloads = newArray();
            if (isKind(entry, "NSString") || isKind(entry, "NSNumber")) {
                ev = asString(entry);
                if (!isPlausibleVersion(ev)) ev = NULL;
            } else {
                ev = firstVersionField(entry, verKeys, 12);
                id ebRaw = firstField(entry, buildKeys, 5);
                eb = (ebRaw && isPlausibleBuild(ebRaw)) ? ebRaw : NULL;
                if (!ev && ebRaw && isPlausibleVersion(ebRaw) &&
                    versionHasDot(ebRaw)) {
                    ev = ebRaw; eb = NULL;
                }
                collectDownloadFields(entry, dlKeys, 6, entryDownloads);
                id ed = MCount(entryDownloads) > 0
                    ? MAt(entryDownloads, 0) : NULL;
                if (!ev && ed) ev = extractDottedVersion(ed, NO, YES);
                if (!ev) {
                    const char *noteKeys[] = {"versionDescription",
                        "localizedDescription", "releaseNotes",
                        "whatsNew", "subtitle", "description"};
                    id note = firstField(entry, noteKeys, 6);
                    if (note) ev = extractDottedVersion(note, YES, NO);
                }
                if (!ev && eb && !versionHasDot(eb) &&
                    (!buildOnly || compareVersions(eb, buildOnly) > 0))
                    buildOnly = eb;
            }
            if (MCount(entryDownloads) > 0 || ev) {
                id rec = newDict();
                dictSet(rec, "version", ev ? ev : nsstr(""));
                dictSet(rec, "build", eb ? eb : nsstr(""));
                dictSet(rec, "downloads", entryDownloads);
                arrAdd(entries, rec);
            }
            // >= : an entry equal to the current best still wins
            // for build/download purposes (latest entry, not top).
            if (ev) {
                NSInteger cmp = ver
                    ? compareVersionBuild(ev, eb, ver, build) : 1;
                if (cmp >= 0) {
                    ver = ev;
                    if (eb || cmp > 0) build = eb;
                }
            }
        }
    }
    // Sort entries newest-first (insertion sort; versions[] is
    // usually short and already near-sorted).
    for (NSUInteger i = 1; i < MCount(entries); i++) {
        id cur = MAt(entries, i);
        NSUInteger j = i;
        while (j > 0) {
            id prev = MAt(entries, j - 1);
            if (compareVersionBuild(dictGet(cur, "version"),
                    dictGet(cur, "build"), dictGet(prev, "version"),
                    dictGet(prev, "build")) <= 0)
                break;
            if (responds(entries, "replaceObjectAtIndex:withObject:")) {
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                    entries, S("replaceObjectAtIndex:withObject:"), j, prev);
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                    entries, S("replaceObjectAtIndex:withObject:"), j - 1, cur);
            }
            j--;
        }
    }
    id downloads = newArray();
    BOOL topInserted = NO;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id rec = MAt(entries, i);
        // Top-level link only leads when the top-level version is
        // strictly newer than every entry; on equality the entry
        // link leads and the top link is just a fallback.
        if (!topInserted && topVer &&
            compareVersionBuild(topVer, topBuild, dictGet(rec, "version"),
                                dictGet(rec, "build")) > 0) {
            for (NSUInteger di = 0; di < MCount(topDownloads); di++)
                addDownloadCandidate(downloads, MAt(topDownloads, di));
            topInserted = YES;
        }
        id eds = dictGet(rec, "downloads");
        if (isKind(eds, "NSArray"))
            for (NSUInteger di = 0; di < MCount(eds); di++)
                addDownloadCandidate(downloads, MAt(eds, di));
    }
    if (!topInserted)
        for (NSUInteger di = 0; di < MCount(topDownloads); di++)
            addDownloadCandidate(downloads, MAt(topDownloads, di));
    // Source-published extra links (ryP0 shape): backup.downloadURL
    // is the source's own mirror of the IPA; status.checkedDownloadURL
    // is the link the source last verified. The old code ignored
    // both, so an app whose upstream release was deleted (Reloc:
    // status.state=broken, checked link HTTP 404, no backup) kept
    // showing as a real update and every tap 404'd. Now: a distinct
    // backup link leads when the primary is marked broken, a healthy
    // checked link is the first fallback, and broken-with-no-backup
    // is reported via brokenOut instead of pretending to update.
    id brokenMsg = NULL;
    {
        id status = isKind(a, "NSDictionary") ? dictGet(a, "status")
                                              : M(a, "status");
        id backup = isKind(a, "NSDictionary") ? dictGet(a, "backup")
                                              : M(a, "backup");
        id backupURL = isKind(backup, "NSDictionary")
            ? asString(dictGet(backup, "downloadURL")) : NULL;
        id state = isKind(status, "NSDictionary")
            ? asString(dictGet(status, "state")) : NULL;
        id checkedURL = isKind(status, "NSDictionary")
            ? asString(dictGet(status, "checkedDownloadURL")) : NULL;
        BOOL isBroken = state && strEq(state, "broken");
        id primary = MCount(downloads) > 0 ? asString(MAt(downloads, 0)) : NULL;
        BOOL backupDistinct = backupURL && strLen(backupURL) > 0 &&
            !(primary && responds(backupURL, "isEqualToString:") &&
              ((BOOL (*)(id, SEL, id))objc_msgSend)(
                  backupURL, S("isEqualToString:"), primary)) &&
            !(checkedURL && responds(backupURL, "isEqualToString:") &&
              ((BOOL (*)(id, SEL, id))objc_msgSend)(
                  backupURL, S("isEqualToString:"), checkedURL));
        if (backupDistinct || (state && strEq(state, "healthy") &&
                               checkedURL && strLen(checkedURL) > 0)) {
            id ordered = newArray();
            if (isBroken && backupDistinct)
                addDownloadCandidate(ordered, backupURL);
            if (primary) addDownloadCandidate(ordered, primary);
            if (backupDistinct) addDownloadCandidate(ordered, backupURL);
            if (state && strEq(state, "healthy"))
                addDownloadCandidate(ordered, checkedURL);
            for (NSUInteger di = 0; di < MCount(downloads); di++)
                addDownloadCandidate(ordered, MAt(downloads, di));
            downloads = ordered;
        }
        if (isBroken && !backupDistinct) {
            id m = asString(dictGet(status, "message"));
            brokenMsg = (m && strLen(m) > 0) ? m
                : nsstr("源链接已失效（HTTP 404）");
        }
    }
    id download = MCount(downloads) > 0 ? MAt(downloads, 0) : NULL;
    if (!ver && download) ver = extractDottedVersion(download, NO, YES);
    if (!ver) {
        const char *noteKeys[] = {"subtitle", "localizedDescription",
            "versionDescription", "releaseNotes", "whatsNew",
            "description", "summary"};
        id note = firstField(a, noteKeys, 7);
        if (note) ver = extractDottedVersion(note, YES, NO);
    }
    if (!ver && buildOnly) build = buildOnly;
    if (verOut) *verOut = ver;
    if (buildOut) *buildOut = build;
    if (dlOut) *dlOut = download;
    if (downloadsOut) *downloadsOut = downloads;
    if (brokenOut) *brokenOut = brokenMsg;
}
// Parse one AltStore-format source JSON dict into records.
static void parseCatalogDict(id cat, id fallbackName, id address,
                             id sourcesOut, id appsOut, id objsOut,
                             id installedMap) {
    if (!cat || !isKind(cat, "NSDictionary")) return;
    id name = asString(dictGet(cat, "name"));
    if (!name) name = fallbackName;
    if (!name) name = nsstr("源");
    id apps = dictGet(cat, "apps");
    NSInteger count = isKind(apps, "NSArray") ? (NSInteger)MCount(apps) : 0;
    id sd = newDict();
    dictSet(sd, "name", name);
    dictSet(sd, "address", address ? asString(address) : nsstr(""));
    id icon = asString(dictGet(cat, "iconURL"));
    if (!icon) icon = asString(dictGet(cat, "icon"));
    if (!icon) icon = asString(dictGet(cat, "headerImage"));
    if (!icon) icon = asString(dictGet(cat, "logo"));
    if (!icon) icon = asString(dictGet(cat, "image"));
    if (!icon && isKind(apps, "NSArray")) {
        // source has no icon: borrow its first app's icon
        for (NSUInteger i = 0; i < MCount(apps) && !icon; i++) {
            id a = MAt(apps, i);
            if (!isKind(a, "NSDictionary")) continue;
            icon = asString(dictGet(a, "iconURL"));
            if (!icon) icon = asString(dictGet(a, "icon"));
        }
    }
    dictSet(sd, "icon", icon ? icon : nsstr(""));
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithInteger:"))
        dictSet(sd, "count", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), count));
    arrAdd(sourcesOut, sd);
    if (!isKind(apps, "NSArray")) return;
    for (NSUInteger i = 0; i < MCount(apps); i++) {
        id a = MAt(apps, i);
        if (!isKind(a, "NSDictionary")) continue;
        id ver = NULL, build = NULL, download = NULL, downloads = NULL;
        id broken = NULL;
        appVersionFields(a, &ver, &build, &download, &downloads, &broken);
        const char *nameKeys[] = {"name", "appName", "title"};
        const char *bundleKeys[] = {"bundleIdentifier", "bundleID",
            "bundleId", "id"};
        const char *iconKeys[] = {"iconURL", "iconUrl", "icon"};
        const char *devKeys[] = {"developerName", "developer", "author"};
        const char *subKeys[] = {"subtitle", "summary", "description"};
        addAppRecord(appsOut, objsOut, installedMap,
                     firstField(a, nameKeys, 3),
                     firstField(a, bundleKeys, 4),
                     ver, build, firstField(a, iconKeys, 3), name, address,
                     download, downloads, firstField(a, devKeys, 3),
                     firstField(a, subKeys, 3), NULL, broken);
    }
}
static id jsonFromData(id data) {
    id cls = CLS("NSJSONSerialization");
    if (!cls || !data || !responds(cls, "JSONObjectWithData:options:error:"))
        return NULL;
    return ((id (*)(id, SEL, id, NSUInteger, id *))objc_msgSend)(
        cls, S("JSONObjectWithData:options:error:"), data, 0, NULL);
}
static id normalizeAddress(id u) {
    id t = u ? asString(u) : NULL;
    if (!t) return NULL;
    id ws = M(CLS("NSCharacterSet"), "whitespaceAndNewlineCharacterSet");
    if (ws && responds(t, "stringByTrimmingCharactersInSet:"))
        t = M1(t, "stringByTrimmingCharactersInSet:", ws);
    if (!t || strLen(t) == 0) return NULL;
    if (!responds(t, "containsString:") ||
        !((BOOL (*)(id, SEL, id))objc_msgSend)(t, S("containsString:"), nsstr("://")))
        t = M1(nsstr("https://"), "stringByAppendingString:", t);
    return t;
}
static BOOL strEqId(id a, id b) {
    return a && b && responds(a, "isEqualToString:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(a, S("isEqualToString:"), b);
}
static id canonicalAddressKey(id u) {
    id t = normalizeAddress(u);
    if (!t) return NULL;
    while (strLen(t) > 8 && hasSuffix(t, "/"))
        t = safeSubstringTo(t, strLen(t) - 1);
    if (responds(t, "lowercaseString")) t = M(t, "lowercaseString");
    return t;
}
static BOOL addressListContains(id list, id addr) {
    id key = canonicalAddressKey(addr);
    if (!key) return NO;
    for (NSUInteger i = 0; i < MCount(list); i++)
        if (strEqId(canonicalAddressKey(MAt(list, i)), key)) return YES;
    return NO;
}
static BOOL sourceAddressRemoved(id addr) {
    id key = canonicalAddressKey(addr);
    return key && gRemovedSourceAddresses &&
        M1(gRemovedSourceAddresses, "objectForKey:", key) != NULL;
}
static BOOL sourceNameRemoved(id name) {
    return name && gRemovedSourceNames &&
        M1(gRemovedSourceNames, "objectForKey:", name) != NULL;
}
// Subscribed addresses in display order: defaults first (the host
// persists add/delete/reorder there), then any store-only extras,
// minus sources deleted this session (a stale in-memory store must
// not resurrect them on manual refresh).
static id effectiveSourceAddresses(void) {
    id out = newArray();
    id defs = M(CLS("NSUserDefaults"), "standardUserDefaults");
    id stored = defs ? M1(defs, "objectForKey:", nsstr("LCAltStoreSourceURLs")) : NULL;
    if (isKind(stored, "NSArray"))
        for (NSUInteger i = 0; i < MCount(stored); i++) {
            id a = normalizeAddress(MAt(stored, i));
            if (a && !sourceAddressRemoved(a) && !addressListContains(out, a))
                arrAdd(out, a);
        }
    id store = storeShared();
    id addresses = store ? M(store, "addresses") : NULL;
    if (isKind(addresses, "NSArray"))
        for (NSUInteger i = 0; i < MCount(addresses); i++) {
            id a = normalizeAddress(MAt(addresses, i));
            if (a && !sourceAddressRemoved(a) && !addressListContains(out, a))
                arrAdd(out, a);
        }
    return out;
}
static id fetchURLData(id urlStr) {
    urlStr = normalizeAddress(urlStr);
    if (!urlStr) return NULL;
    if (hasSuffix(urlStr, ".json") && responds(urlStr, "hasPrefix:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(urlStr, S("hasPrefix:"), nsstr("file://"))) {
        id dataCls = CLS("NSData");
        id path = safeSubstringFrom(urlStr, 7);
        return (dataCls && responds(dataCls, "dataWithContentsOfFile:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(dataCls, S("dataWithContentsOfFile:"), path)
            : NULL;
    }
    id urlCls = CLS("NSURL");
    id url = (urlCls && urlStr && responds(urlCls, "URLWithString:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(urlCls, S("URLWithString:"), urlStr) : NULL;
    if (!url) return NULL;
    id reqCls = CLS("NSMutableURLRequest");
    id req = (reqCls && responds(reqCls, "requestWithURL:cachePolicy:timeoutInterval:"))
        ? ((id (*)(id, SEL, id, NSUInteger, double))objc_msgSend)(
            reqCls, S("requestWithURL:cachePolicy:timeoutInterval:"), url, 1, 10.0)
        : NULL;
    if (req && responds(req, "setValue:forHTTPHeaderField:")) {
        // Source JSON must be current: a CDN/proxy-cached copy
        // hands out the previous release's downloadURL, which
        // 404s once the publisher replaces the asset (Reloc).
        ((void (*)(id, SEL, id, id))objc_msgSend)(req,
            S("setValue:forHTTPHeaderField:"),
            nsstr("no-cache"), nsstr("Cache-Control"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(req,
            S("setValue:forHTTPHeaderField:"),
            nsstr("no-cache"), nsstr("Pragma"));
    }
    id connCls = CLS("NSURLConnection");
    if (req && connCls && responds(connCls, "sendSynchronousRequest:returningResponse:error:"))
        return ((id (*)(id, SEL, id, id *, id *))objc_msgSend)(
            connCls, S("sendSynchronousRequest:returningResponse:error:"), req, NULL, NULL);
    id dataCls = CLS("NSData");
    return (dataCls && responds(dataCls, "dataWithContentsOfURL:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(dataCls, S("dataWithContentsOfURL:"), url)
        : NULL;
}
// Reliable data path (manual refresh): fetch every subscribed source
// JSON directly, then fill gaps from LCSourceView's on-disk cache in
// Library/Caches/AltStoreSourceCache + Library/Caches/LCSourceView
// (SHA256(address).json files written by -[LCSVStore writeCache:address:]).
// The old fallback scanned Documents (wrong place) and only fetched
// URLs when the cache scan found nothing, so updates read as 0.
static id gBgSources, gBgApps, gBgObjs;
static void dataDoneCallback(void *ctx);
static BOOL sourceNameExists(id sources, id name) {
    if (!name) return NO;
    for (NSUInteger i = 0; i < MCount(sources); i++) {
        id n = dictGet(MAt(sources, i), "name");
        if (n && ((BOOL (*)(id, SEL, id))objc_msgSend)(n, S("isEqualToString:"), name))
            return YES;
    }
    return NO;
}
static NSInteger scanCacheDir(id dir, id sourcesOut, id appsOut, id objsOut,
                              id installedMap) {
    NSInteger files = 0;
    id entries = dirEntries(dir);
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id f = MAt(entries, i);
        if (!hasSuffix(f, ".json")) continue;
        id path = M1(dir, "stringByAppendingPathComponent:", f);
        id dataCls = CLS("NSData");
        id data = (dataCls && responds(dataCls, "dataWithContentsOfFile:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(dataCls, S("dataWithContentsOfFile:"), path)
            : NULL;
        // NSData has length, not count: MCount(data) was always 0,
        // so the 8MB cap never fired.
        NSUInteger dataLen = (data && responds(data, "length"))
            ? ((NSUInteger (*)(id, SEL))objc_msgSend)(data, S("length")) : 0;
        if (!data || dataLen > 8000000) continue;
        id obj = jsonFromData(data);
        if (!isKind(obj, "NSDictionary") || !dictGet(obj, "apps")) continue;
        if (sourceNameRemoved(asString(dictGet(obj, "name")))) continue;
        if (sourceNameExists(sourcesOut, asString(dictGet(obj, "name")))) continue;
        parseCatalogDict(obj, NULL, NULL, sourcesOut, appsOut, objsOut, installedMap);
        files++;
    }
    return files;
}
static id intString(NSInteger n) {
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithInteger:"))
        return M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), n), "description");
    return nsstr("0");
}
static id slotBuffer(NSUInteger n, id **out) {
    id cls = CLS("NSMutableData");
    id d = (cls && responds(cls, "dataWithLength:"))
        ? ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
            cls, S("dataWithLength:"), (n ? n : 1) * sizeof(id)) : NULL;
    *out = (d && responds(d, "mutableBytes"))
        ? (id *)M(d, "mutableBytes") : NULL;
    return d ? retain(d) : NULL;
}
static void fetchSlotCallback(void *ctx, unsigned long i) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id *addrs = ((id **)ctx)[0];
    id *slots = ((id **)ctx)[1];
    if (addrs[i]) slots[i] = retain(fetchURLData(addrs[i]));
    if (pool) MV(pool, "release");
}
static void dataWorkCallback(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id sourcesOut = retain(newArray());
    id appsOut = retain(newArray());
    id objsOut = retain(newArray());
    id installedMap = gBgInstalledMap ? gBgInstalledMap : newDict();
    fillInstalledFromDisk(installedMap); // merge disk (store entries win)
    // 1) fetch every subscribed source JSON live (manual refresh)
    NSInteger fetched = 0, fetchTotal = 0;
    id urls = gBgAddresses;
    if (!isKind(urls, "NSArray")) { // empty = all deleted, no fallback
        id defs = M(CLS("NSUserDefaults"), "standardUserDefaults");
        urls = defs ? M1(defs, "objectForKey:", nsstr("LCAltStoreSourceURLs")) : NULL;
    }
    if (isKind(urls, "NSArray")) {
        NSUInteger n = MCount(urls);
        if (n > 30) n = 30;
        // Parallel fetch (was serial: 7 sources x network latency,
        // one slow source stalled the whole refresh). Each slot is
        // written by exactly one iteration; parse stays serial.
        id *slots = NULL, *addrs = NULL;
        id slotBuf = slotBuffer(n, &slots);
        id addrBuf = slotBuffer(n, &addrs);
        if (!slots || !addrs) {
            if (slotBuf) MV(slotBuf, "release");
            if (addrBuf) MV(addrBuf, "release");
            slots = addrs = NULL;
            n = 0;
        }
        for (NSUInteger i = 0; i < n; i++) addrs[i] = asString(MAt(urls, i));
        void *applyFn = dlsym((void *)-2, "dispatch_apply_f");
        void *qFn = dlsym((void *)-2, "dispatch_get_global_queue");
        dispatch_queue_t gq = qFn
            ? ((dispatch_queue_t (*)(long, unsigned long))qFn)(0, 0) : NULL;
        if (applyFn && gq && n > 1) {
            // ctx layout shared with fetchSlotCallback below
            void *ctx[2] = { (void *)addrs, (void *)slots };
            ((void (*)(unsigned long, dispatch_queue_t, void *,
                       void (*)(void *, unsigned long)))applyFn)(
                n, gq, ctx, fetchSlotCallback);
        } else {
            for (NSUInteger i = 0; i < n; i++)
                if (addrs[i]) slots[i] = retain(fetchURLData(addrs[i]));
        }
        for (NSUInteger i = 0; i < n; i++) {
            id u = addrs[i];
            if (!u) continue;
            fetchTotal++;
            id obj = jsonFromData(slots[i]);
            if (slots[i]) MV(slots[i], "release");
            if (isKind(obj, "NSDictionary") && dictGet(obj, "apps")) {
                if (sourceNameExists(sourcesOut, asString(dictGet(obj, "name"))))
                    continue;
                parseCatalogDict(obj, NULL, u, sourcesOut, appsOut, objsOut, installedMap);
                fetched++;
            }
        }
        if (slotBuf) MV(slotBuf, "release");
        if (addrBuf) MV(addrBuf, "release");
    }
    // 2) fill gaps from LCSourceView cache (Library/Caches, not Documents)
    if (fetchTotal == 0 || fetched >= fetchTotal) {
        // all live: cache scan would only re-parse duplicates
    } else {
    id caches = cachesPath();
    (void)scanCacheDir(pathJoin(caches, "AltStoreSourceCache"),
                               sourcesOut, appsOut, objsOut, installedMap);
    (void)scanCacheDir(pathJoin(caches, "LCSourceView"),
                               sourcesOut, appsOut, objsOut, installedMap);
    (void)scanCacheDir(pathJoin(documentsPath(), "AltStoreSourceCache"),
                               sourcesOut, appsOut, objsOut, installedMap);
    }
    gBgSources = sourcesOut; gBgApps = appsOut; gBgObjs = objsOut;
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, dataDoneCallback);
}
// Capture store state on the main thread, then run the reliable
// fetch+cache parse on a background queue.
static void startDataWork(void) {
    if (gLoading) return;
    gLoading = YES;
    gDataWorkGen = gManualGen;
    id store = storeShared();
    id addresses = effectiveSourceAddresses();
    if (gBgAddresses) MV(gBgAddresses, "release");
    gBgAddresses = addresses ? retain(addresses) : NULL;
    if (gBgInstalledMap) MV(gBgInstalledMap, "release");
    gBgInstalledMap = retain(installedMapFromStore(store));
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, NULL, dataWorkCallback);
    else dataWorkCallback(NULL);
}
static void dataDoneCallback(void *ctx) {
    (void)ctx;
    gLoading = NO;
    if (gManualRefreshing && gDataWorkGen != gManualGen) {
        // Stale fetch: a newer manual refresh started while this
        // one ran (its own startDataWork was blocked by gLoading).
        // Drop this result instead of merging it and killing the
        // new refresh's spinner, then fetch for the new generation.
        // (No newer refresh: fall through and keep the data.)
        if (gBgSources) MV(gBgSources, "release");
        if (gBgApps) MV(gBgApps, "release");
        if (gBgObjs) MV(gBgObjs, "release");
        gBgSources = gBgApps = gBgObjs = NULL;
        startDataWork();
        return;
    }
    if (MCount(gBgSources) == 0 && MCount(gBgApps) == 0) {
        // total read failure: keep whatever we already show
        if (gBgSources) MV(gBgSources, "release");
        if (gBgApps) MV(gBgApps, "release");
        if (gBgObjs) MV(gBgObjs, "release");
        gBgSources = gBgApps = gBgObjs = NULL;
        gManualRefreshing = NO;
        if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
            MV(gRefreshControl, "endRefreshing");
        gDataVersion++;
        refresh();
        return;
    }
    if (MCount(gBgSources) > 0 &&
        MCount(gBgSources) >= MCount(gSources)) {
        // Preserve the previous (subscription) order: bg fetch +
        // cache fill appends late sources at the end, which moved
        // e.g. Sidelix to the bottom behind the tab bar.
        if (MCount(gSources) > 0) {
            id ordered = retain(newArray());
            id used = newDict();
            for (NSUInteger i = 0; i < MCount(gSources); i++) {
                id oldName = dictGet(MAt(gSources, i), "name");
                for (NSUInteger j = 0; j < MCount(gBgSources); j++) {
                    id cand = MAt(gBgSources, j);
                    id cn = dictGet(cand, "name");
                    id key = cn ? cn : nsstr("");
                    if (M1(used, "objectForKey:", key)) continue;
                    if (oldName && cn && ((BOOL (*)(id, SEL, id))objc_msgSend)(
                            cn, S("isEqualToString:"), oldName)) {
                        arrAdd(ordered, cand);
                        ((void (*)(id, SEL, id, id))objc_msgSend)(
                            used, S("setObject:forKey:"), nsstr("1"), key);
                        break;
                    }
                }
            }
            for (NSUInteger j = 0; j < MCount(gBgSources); j++) {
                id cand = MAt(gBgSources, j);
                id cn = dictGet(cand, "name");
                id key = cn ? cn : nsstr("");
                if (!M1(used, "objectForKey:", key)) arrAdd(ordered, cand);
            }
            if (MCount(ordered) == MCount(gBgSources)) {
                MV(gBgSources, "release");
                gBgSources = ordered;
            } else MV(ordered, "release");
        }
        if (gSources) MV(gSources, "release");
        gSources = gBgSources;
    } else if (gBgSources) MV(gBgSources, "release");
    mergeAppRecords(gBgApps, gBgObjs); // retain + update, never empty
    if (gBgApps) MV(gBgApps, "release");
    if (gBgObjs) MV(gBgObjs, "release");
    gBgSources = gBgApps = gBgObjs = NULL;
    gDataLoaded = YES;
    gAppsLoadedAll = YES;
    refreshInstalledFields(); // recomputes counts itself
    gManualRefreshing = NO;
    if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
        MV(gRefreshControl, "endRefreshing");
    savePrefs(); // cache sources + count for next entry
    gDataVersion++;
    refresh();
}
// Primary: read LCSourceView's LCSVStore at runtime, lazily.
// First screen: source cards only (name/icon/app count). App records
// are parsed only when entering a source, searching, or updates.
static id storeShared(void) {
    id storeCls = CLS("LCSVStore");
    if (!storeCls || !responds(storeCls, "shared")) return NULL;
    return M(storeCls, "shared");
}
static BOOL loadSourcesFromStore(void) {
    id store = storeShared();
    if (!store) return NO;
    id addresses = effectiveSourceAddresses();
    if (!isKind(addresses, "NSArray") || MCount(addresses) == 0) return NO;
    id sourcesOut = retain(newArray());
    gCatalogsMissing = 0;
    for (NSUInteger i = 0; i < MCount(addresses); i++) {
        id addr = MAt(addresses, i);
        id catalog = responds(store, "catalogFor:")
            ? M1(store, "catalogFor:", addr) : NULL;
        if (!catalog || !isKind(M(catalog, "apps"), "NSArray"))
            gCatalogsMissing++;
        id name = catalog ? asString(M(catalog, "name")) : NULL;
        if (!name && responds(store, "nameFor:")) name = asString(M1(store, "nameFor:", addr));
        if (!name && responds(store, "aliasFor:")) name = asString(M1(store, "aliasFor:", addr));
        id icon = catalog ? asString(M(catalog, "icon")) : NULL;
        id apps = catalog ? M(catalog, "apps") : NULL;
        NSInteger count = isKind(apps, "NSArray") ? (NSInteger)MCount(apps) : 0;
        if (!catalog) { // just-added source: keep its local card as-is
            for (NSUInteger j = 0; j < MCount(gSources); j++) {
                id old = MAt(gSources, j);
                if (!addressListContains(
                        ({ id one = newArray(); arrAdd(one, dictGet(old, "address")); one; }),
                        addr)) continue;
                if (!name) name = dictGet(old, "name");
                if (!icon) icon = dictGet(old, "icon");
                id oc = dictGet(old, "count");
                if (oc && responds(oc, "integerValue"))
                    count = ((NSInteger (*)(id, SEL))objc_msgSend)(oc, S("integerValue"));
                break;
            }
        }
        if (!name) name = nsstr("源");
        id sd = newDict();
        dictSet(sd, "name", name);
        dictSet(sd, "address", asString(addr) ? asString(addr) : nsstr(""));
        dictSet(sd, "icon", icon ? icon : nsstr(""));
        id numCls = CLS("NSNumber");
        if (numCls && responds(numCls, "numberWithInteger:"))
            dictSet(sd, "count", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), count));
        // carry over update badge from previous load, if any
        for (NSUInteger j = 0; j < MCount(gSources); j++) {
            id old = MAt(gSources, j);
            id oldName = dictGet(old, "name");
            if (oldName && ((BOOL (*)(id, SEL, id))objc_msgSend)(
                    oldName, S("isEqualToString:"), name)) {
                id ups = dictGet(old, "updates");
                if (ups) dictSet(sd, "updates", ups);
                break;
            }
        }
        arrAdd(sourcesOut, sd);
    }
    if (gCatalogsMissing > 0 &&
        gCatalogsMissing == (NSInteger)MCount(addresses)) {
        // no catalog in memory: keep cached sources, don't show
        // placeholder cards; manual refresh will load them
        MV(sourcesOut, "release");
        return MCount(gSources) > 0;
    }
    if (MCount(gSources) > MCount(sourcesOut)) {
        // Partial store read must not drop sources (or overwrite
        // the persisted complete list): merge counts/icons into
        // the existing ordered list and keep it whole.
        for (NSUInteger i = 0; i < MCount(sourcesOut); i++) {
            id ns = MAt(sourcesOut, i);
            id nn = dictGet(ns, "name");
            for (NSUInteger j = 0; j < MCount(gSources); j++) {
                id os = MAt(gSources, j);
                id on = dictGet(os, "name");
                if (nn && on && ((BOOL (*)(id, SEL, id))objc_msgSend)(
                        on, S("isEqualToString:"), nn)) {
                    if (dictGet(ns, "count")) dictSet(os, "count", dictGet(ns, "count"));
                    if (dictGet(ns, "icon")) dictSet(os, "icon", dictGet(ns, "icon"));
                    break;
                }
            }
        }
        MV(sourcesOut, "release");
        gDataLoaded = YES;
        gDataVersion++;
        return YES;
    }
    if (gSources) MV(gSources, "release");
    gSources = sourcesOut;
    gDataLoaded = YES;
    gDataVersion++;
    return YES;
}
// Ask LCSourceView to load catalogs that aren't in memory yet.
// Without this, catalogFor: stays nil and updates read as 0.
static void triggerCatalogLoad(BOOL refresh) {
    id store = storeShared();
    if (!store || !responds(store, "load:refresh:")) return;
    id addresses = effectiveSourceAddresses();
    for (NSUInteger i = 0; i < MCount(addresses); i++) {
        id addr = MAt(addresses, i);
        id catalog = responds(store, "catalogFor:")
            ? M1(store, "catalogFor:", addr) : NULL;
        if (refresh || !catalog || !isKind(M(catalog, "apps"), "NSArray"))
            ((void (*)(id, SEL, id, BOOL))objc_msgSend)(
                store, S("load:refresh:"), addr, refresh);
    }
}
// Delayed refresh callbacks carry the generation they were
// scheduled for; one left over from a cancelled/finished refresh
// must not parse, fall back, or finish a newer refresh.
static id manualGenArg(void) {
    id cls = CLS("NSNumber");
    return (cls && responds(cls, "numberWithInteger:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            cls, S("numberWithInteger:"), gManualGen) : NULL;
}
static BOOL manualGenMatches(id arg) {
    // NULL / non-number = immediate in-process call, not delayed.
    if (!arg || !responds(arg, "integerValue")) return YES;
    return ((NSInteger (*)(id, SEL))objc_msgSend)(
        arg, S("integerValue")) == gManualGen;
}
// Manual refresh only: parse all apps on the next runloop turn
// (records only, no icons) to refresh the update count.
static void scheduleCountParse(void) {
    if (!gManualRefreshing) return;
    if (gAppsLoadedAll || gCountParseScheduled || !gHelper) return;
    if (!storeShared()) return; // fallback path parses everything
    gCountParseScheduled = YES;
    if (responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("parseAllApps:"), manualGenArg(), 0.05);
    else gCountParseScheduled = NO;
}
// Parse app records on demand. onlySource=NULL parses every source
// (search / updates); otherwise only that source's apps.
static void ensureAppsLoaded(id onlySource) {
    if (gAppsLoadedAll) return;
    if (onlySource && gAppsLoadedSource &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(
            gAppsLoadedSource, S("isEqualToString:"), onlySource))
        return;
    id store = storeShared();
    if (!store) return; // fallback path parses everything in bg
    loadPrefsOnce();
    id addresses = effectiveSourceAddresses();
    if (!isKind(addresses, "NSArray")) return;
    // No installedMap here: refreshInstalledFields() below redoes
    // the store+disk scan and overwrites every record's installed
    // fields, so building the map first was a duplicate full
    // plist scan on the main thread (and on the early-return
    // paths it was built and never used at all).
    id appsOut = retain(newArray());
    id objsOut = retain(newArray());
    NSInteger missing = 0;
    for (NSUInteger i = 0; i < MCount(addresses); i++) {
        id addr = MAt(addresses, i);
        id catalog = responds(store, "catalogFor:")
            ? M1(store, "catalogFor:", addr) : NULL;
        if (!catalog || !isKind(M(catalog, "apps"), "NSArray")) {
            missing++;
            continue;
        }
        id name = asString(M(catalog, "name"));
        if (!name) name = nsstr("源");
        if (onlySource && !((BOOL (*)(id, SEL, id))objc_msgSend)(
                name, S("isEqualToString:"), onlySource))
            continue;
        id apps = M(catalog, "apps");
        if (!isKind(apps, "NSArray")) continue;
        for (NSUInteger j = 0; j < MCount(apps); j++) {
            id a = MAt(apps, j);
            if (!a) continue;
            id ver = NULL, build = NULL, download = NULL, downloads = NULL;
            id broken = NULL;
            appVersionFields(a, &ver, &build, &download, &downloads, &broken);
            addAppRecord(appsOut, objsOut, NULL,
                         M(a, "name"), M(a, "bundleID"), ver,
                         build, M(a, "icon"), name, addr, download, downloads,
                         M(a, "developer"), M(a, "summary"), a, broken);
        }
    }
    // Never clobber richer data (e.g. bg fetch result) with an
    // empty/partial store parse: that made the updates page show
    // "no cache" right after a successful manual refresh.
    if (MCount(appsOut) == 0 && MCount(gApps) > 0) {
        MV(appsOut, "release"); MV(objsOut, "release");
        gDataVersion++;
        return;
    }
    if (!onlySource && MCount(gApps) > MCount(appsOut) && gAppsLoadedAll) {
        MV(appsOut, "release"); MV(objsOut, "release");
        gDataVersion++;
        return;
    }
    NSUInteger parsedCount = MCount(appsOut);
    mergeAppRecords(appsOut, objsOut);
    MV(appsOut, "release"); MV(objsOut, "release");
    // Fresh disk-first re-match: retained/cached installed fields
    // must not survive a newer scan (current == latest poison).
    refreshInstalledFields();
    if (gAppsLoadedSource) { MV(gAppsLoadedSource, "release"); gAppsLoadedSource = NULL; }
    if (onlySource) {
        // don't mark loaded when this source's catalog wasn't readable,
        // so re-entering retries after LCSourceView loads it
        if (parsedCount > 0) gAppsLoadedSource = retain(onlySource);
        // catalog not in memory: stays empty until manual refresh
    } else {
        gCatalogsMissing = missing;
        gAppsLoadedAll = (missing == 0);
        recomputeCounts(); // partial count now, exact when complete
    }
    gDataVersion++;
}
// Entering the page: cache only. Show persisted sources/count (or
// source metadata already in memory); never trigger catalog loads,
// parse all apps, or fetch URLs here — that is manual-refresh only.
static void loadCachedData(void) {
    if (gDataLoaded) return;
    loadPrefsOnce(); // restores cachedSources + cachedApps + count
    if (MCount(gApps) > 0) refreshInstalledFields();
    if (MCount(gSources) > 0) { gDataLoaded = YES; return; }
    if (loadSourcesFromStore()) return; // metadata only, no loading
    gDataLoaded = YES; // empty until user taps refresh
}
static void loadData(BOOL force) {
    // Manual refresh path only (force=YES from the refresh button).
    if (gLoading) return;
    if (gDataLoaded && !force) return;
    if (loadSourcesFromStore()) {
        scheduleCountParse();
        return;
    }
    id store = storeShared();
    if (store && responds(store, "load:refresh:")) {
        id addresses = effectiveSourceAddresses();
        for (NSUInteger i = 0; i < MCount(addresses); i++)
            ((void (*)(id, SEL, id, BOOL))objc_msgSend)(
                store, S("load:refresh:"), MAt(addresses, i), YES);
        if (MCount(addresses)) { gDataLoaded = YES; return; }
    }
    startDataWork();
}

// ---- UI ----
static void loadLayoutOnce(void) {
    if (gLayoutLoaded) return;
    gLayoutLoaded = YES;
    id path = prefsPath();
    id cls = CLS("NSDictionary");
    id d = (cls && path && fileExists(path) && responds(cls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), path)
        : NULL;
    if (d) {
        // Display scheme: one or two per row. Legacy three/four
        // values fall back to two.
        id cols = dictGet(d, "cols");
        if (cols && responds(cols, "integerValue")) {
            NSInteger c = ((NSInteger (*)(id, SEL))objc_msgSend)(
                cols, S("integerValue"));
            gCols = (c == 1 || c == 2) ? c : 2;
        }
        // Legacy combined switch migrates to both new switches.
        id sem = dictGet(d, "sourceEditMode");
        if (sem && responds(sem, "boolValue"))
            gSourceDeleteMode = gSourceReorderMode = MB(sem, "boolValue");
        id sdm = dictGet(d, "sourceDeleteMode");
        if (sdm && responds(sdm, "boolValue")) gSourceDeleteMode = MB(sdm, "boolValue");
        id srm = dictGet(d, "sourceReorderMode");
        if (srm && responds(srm, "boolValue")) gSourceReorderMode = MB(srm, "boolValue");
    }
    // Wallpaper is owned by the App page: follow its persisted
    // __wallOn__ (Documents/LCSimpleGrid/custom.plist). Live changes
    // arrive via LCWallpaperOnChanged. No source-page entry/state.
    id appPath = pathJoin(pathJoin(documentsPath(), "LCSimpleGrid"),
                          "custom.plist");
    id ad = (cls && appPath && fileExists(appPath) &&
             responds(cls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), appPath)
        : NULL;
    id wall = dictGet(ad, "__wallOn__");
    if (wall && responds(wall, "boolValue")) gWallOn = MB(wall, "boolValue");
}
// Layout merge runs on prefsSaveQueue (same serial queue as
// savePrefs snapshots), reading the file only when its turn
// comes: it therefore merges over the newest snapshot instead
// of racing it. Values are captured at call time so the last
// enqueued writer always carries the last user change.
typedef struct { NSInteger cols; BOOL del; BOOL reo; id path; } LayoutJob_;
static void saveLayoutWork(void *ctx) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id jobData = (id)ctx;
    LayoutJob_ *job = (jobData && responds(jobData, "mutableBytes"))
        ? (LayoutJob_ *)M(jobData, "mutableBytes") : NULL;
    if (job && job->path) {
        id cls = CLS("NSMutableDictionary");
        id d = (cls && fileExists(job->path) &&
                responds(cls, "dictionaryWithContentsOfFile:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(
                cls, S("dictionaryWithContentsOfFile:"), job->path)
            : NULL;
        if (!d) d = newDict();
        // nsstr keys, not dictSet/keyStr: this runs on the save
        // queue and keyStr's cache is main-thread state.
        id numCls = CLS("NSNumber");
        if (numCls && responds(d, "setObject:forKey:") &&
            responds(numCls, "numberWithInteger:"))
            ((void (*)(id, SEL, id, id))objc_msgSend)(d,
                S("setObject:forKey:"),
                ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), job->cols),
                nsstr("cols"));
        if (numCls && responds(d, "setObject:forKey:") &&
            responds(numCls, "numberWithBool:")) {
            ((void (*)(id, SEL, id, id))objc_msgSend)(d,
                S("setObject:forKey:"),
                ((id (*)(id, SEL, BOOL))objc_msgSend)(
                    numCls, S("numberWithBool:"), job->del),
                nsstr("sourceDeleteMode"));
            ((void (*)(id, SEL, id, id))objc_msgSend)(d,
                S("setObject:forKey:"),
                ((id (*)(id, SEL, BOOL))objc_msgSend)(
                    numCls, S("numberWithBool:"), job->reo),
                nsstr("sourceReorderMode"));
        }
        if (responds(d, "removeObjectForKey:")) {
            MV1(d, "removeObjectForKey:", nsstr("wallpaper")); // legacy own state
            MV1(d, "removeObjectForKey:", nsstr("sourceEditMode")); // legacy combined
        }
        if (responds(d, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                d, S("writeToFile:atomically:"), job->path, YES);
    }
    if (job && job->path) MV(job->path, "release");
    if (jobData) MV(jobData, "release");
    if (pool) MV(pool, "release");
}
static void saveLayout(void) {
    // merge into prefs.plist alongside enabled/ignored
    ensurePrefsDir();
    id path = prefsPath();
    if (!path) return;
    id jobData = NULL; LayoutJob_ *job = NULL;
    id cls = CLS("NSMutableData");
    if (cls && responds(cls, "dataWithLength:"))
        jobData = retain(((id (*)(id, SEL, NSUInteger))objc_msgSend)(
            cls, S("dataWithLength:"), sizeof(LayoutJob_)));
    if (jobData && responds(jobData, "mutableBytes"))
        job = (LayoutJob_ *)M(jobData, "mutableBytes");
    if (!job) { if (jobData) MV(jobData, "release"); return; }
    job->cols = gCols;
    job->del = gSourceDeleteMode;
    job->reo = gSourceReorderMode;
    job->path = retain(path);
    dispatch_queue_t saveQ = prefsSaveQueue();
    if (saveQ) dispatch_async_f(saveQ, jobData, saveLayoutWork);
    else saveLayoutWork(jobData); // no queue: old synchronous merge
}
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
// 1 = source page, 0 = other, -1 = unknown
static NSInteger pageState(void) {
    // A stale secondary view (no sender exists anymore) must not
    // permanently hijack page detection once it leaves the window.
    if (gSecondaryView && !M(gSecondaryView, "window")) {
        MV(gSecondaryView, "release"); gSecondaryView = NULL;
    }
    if (gSecondaryView) return 1; // shown in App-page secondary menu
    id root = rootVC();
    if (!root) return -1;
    id tbc = findTabBarController(root, 0);
    if (!tbc) return -1;
    id selVC = M(tbc, "selectedViewController");
    id item = selVC ? M(selVC, "tabBarItem") : NULL;
    id title = item ? M(item, "title") : NULL;
    if (title) return strEq(title, "\xe6\xba\x90") ? 1 : 0; // 源
    if (responds(tbc, "selectedIndex")) {
        NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(tbc, S("selectedIndex"));
        return idx == 0 ? 1 : 0;
    }
    return -1;
}
static id hostView(void) {
    if (gSecondaryView && !M(gSecondaryView, "window")) {
        MV(gSecondaryView, "release"); gSecondaryView = NULL;
    }
    if (gSecondaryView) return gSecondaryView;
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (tbc) {
        id selVC = M(tbc, "selectedViewController");
        id top = selVC ? M(selVC, "topViewController") : NULL;
        id v = M(top ? top : selVC, "view");
        if (v) return v;
    }
    return root ? M(root, "view") : NULL;
}
// Authoritative size from scene orientation + screen min/max:
// host view/window bounds can both keep the swapped landscape
// size after a video-guest return while the scene is portrait.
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
        if (orient == 1 || orient == 2) {
            CGSize r; r.width = pw; r.height = ph; return r;
        }
        if (orient == 3 || orient == 4) {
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
// Same landscape-return restore as the App grid: anchored
// full-screen ancestors that kept the landscape height after
// uprighting clipped the source overlay to the top half with
// the native list below. Convert BOUNDS, not FRAME.
static void restoreHostChain(id view) {
    if (!view) return;
    id win = M(view, "window");
    if (!win && gOverlay) win = M(gOverlay, "window");
    if (!win) return;
    CGSize eff = effectiveHostSize(view);
    CGRect wb = rectMake(0, 0, eff.width, eff.height);
    if (wb.size.width <= 0 || wb.size.height <= 0) return;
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
static id findBrowserIn(id vc, int depth) {
    if (!vc || depth > 10) return NULL;
    if (classNameContains(vc, "LCSVBrowser")) return vc;
    // Renamed/module-prefixed browser: match by signature
    // (-install: + -updateAll + -openHostInstaller: verified).
    if (responds(vc, "install:") && responds(vc, "updateAll") &&
        responds(vc, "openHostInstaller:"))
        return vc;
    // Navigation stacks and tab controllers keep their VCs in
    // viewControllers, not childViewControllers -- the browser
    // was missed there, which dropped install into openURL.
    id stack = M(vc, "viewControllers");
    for (NSUInteger i = 0; i < MCount(stack); i++) {
        id f = findBrowserIn(MAt(stack, i), depth + 1);
        if (f) return f;
    }
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++) {
        id f = findBrowserIn(MAt(children, i), depth + 1);
        if (f) return f;
    }
    id presented = M(vc, "presentedViewController");
    if (presented) return findBrowserIn(presented, depth + 1);
    return NULL;
}
static id findBrowser(void) {
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    id selVC = tbc ? M(tbc, "selectedViewController") : NULL;
    id f = findBrowserIn(selVC, 0);
    if (!f && tbc) f = findBrowserIn(tbc, 0);
    return f ? f : findBrowserIn(root, 0);
}
static BOOL guestForeground(void) {
    id root = rootVC();
    if (!root) return NO;
    id vc = root;
    for (int depth = 0; vc && depth < 8; depth++) {
        id presented = M(vc, "presentedViewController");
        if (!presented) break;
        if (isKind(presented, "UIAlertController") ||
            isKind(presented, "UIImagePickerController") ||
            isKind(presented, "UIDocumentPickerViewController"))
            return NO;
        if (classNameContains(presented, "LCSV")) return NO;
        CGRect f = MRect(M(presented, "view"), "frame");
        CGRect rf = MRect(M(root, "view"), "bounds");
        if (rf.size.width > 0 && f.size.width > rf.size.width * 0.5 &&
            f.size.height > rf.size.height * 0.4)
            return YES;
        vc = presented;
    }
    return NO;
}
static BOOL isDarkMode(id view) {
    id tc = view ? M(view, "traitCollection") : NULL;
    if (!tc || !responds(tc, "userInterfaceStyle")) return NO;
    return ((NSInteger (*)(id, SEL))objc_msgSend)(tc, S("userInterfaceStyle")) == 2;
}
static id colorRGBA(CGFloat r, CGFloat g, CGFloat b, CGFloat a) {
    id cls = CLS("UIColor");
    if (!cls || !responds(cls, "colorWithRed:green:blue:alpha:")) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        cls, S("colorWithRed:green:blue:alpha:"), r, g, b, a);
}
static id labelColor(void) { return M(CLS("UIColor"), "labelColor"); }
// Full-strength label color (darker in light mode, adaptive in
// dark mode) instead of washed-out secondary text over wallpaper.
static id secondaryColor(void) {
    return labelColor();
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
static id fontOf(CGFloat size, BOOL bold) {
    id cls = CLS("UIFont");
    if (!cls) return NULL;
    if (bold && responds(cls, "boldSystemFontOfSize:"))
        return ((id (*)(id, SEL, CGFloat))objc_msgSend)(cls, S("boldSystemFontOfSize:"), size);
    return responds(cls, "systemFontOfSize:")
        ? ((id (*)(id, SEL, CGFloat))objc_msgSend)(cls, S("systemFontOfSize:"), size) : NULL;
}
static id makeLabel(id parent, id text, CGRect frame, CGFloat size, BOOL bold, id color) {
    id cls = CLS("UILabel");
    if (!cls) return NULL;
    id lbl = M(cls, "alloc");
    if (!lbl) return NULL;
    lbl = ((id (*)(id, SEL, CGRect))objc_msgSend)(lbl, S("initWithFrame:"), frame);
    if (!lbl) return NULL;
    MV1(lbl, "setText:", text ? text : nsstr(""));
    id f = fontOf(size, bold);
    if (f) MV1(lbl, "setFont:", f);
    if (color) MV1(lbl, "setTextColor:", color);
    MVL(lbl, "setNumberOfLines:", 1);
    if (responds(lbl, "setLineBreakMode:")) MVL(lbl, "setLineBreakMode:", 4); // truncating tail
    if (responds(lbl, "setAdjustsFontSizeToFitWidth:"))
        MVB(lbl, "setAdjustsFontSizeToFitWidth:", YES);
    if (responds(lbl, "setMinimumScaleFactor:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            lbl, S("setMinimumScaleFactor:"), 0.45);
    if (parent) MV1(parent, "addSubview:", lbl);
    return lbl;
}
// Full-text label: never truncate name/source/version. Char-wrap
// (breaks long spaceless names too) over the given line count,
// plus shrink-to-fit down to 0.4x, so every scheme (1/2/3/4 per
// row) shows the complete text instead of an ellipsis.
static void fullText(id lbl, NSInteger lines) {
    if (!lbl) return;
    MVL(lbl, "setNumberOfLines:", lines);
    if (responds(lbl, "setLineBreakMode:"))
        MVL(lbl, "setLineBreakMode:", 1); // char wrapping
    if (responds(lbl, "setAdjustsFontSizeToFitWidth:"))
        MVB(lbl, "setAdjustsFontSizeToFitWidth:", YES);
    if (responds(lbl, "setMinimumScaleFactor:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            lbl, S("setMinimumScaleFactor:"), 0.4);
    if (responds(lbl, "setBaselineAdjustment:"))
        MVL(lbl, "setBaselineAdjustment:", 1); // align centres
}
// Button titles: shrink instead of truncating.
static void fullButtonTitle(id btn) {
    id lbl = btn ? M(btn, "titleLabel") : NULL;
    if (!lbl) return;
    MVL(lbl, "setNumberOfLines:", 1);
    if (responds(lbl, "setLineBreakMode:"))
        MVL(lbl, "setLineBreakMode:", 1);
    if (responds(lbl, "setAdjustsFontSizeToFitWidth:"))
        MVB(lbl, "setAdjustsFontSizeToFitWidth:", YES);
    if (responds(lbl, "setMinimumScaleFactor:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            lbl, S("setMinimumScaleFactor:"), 0.5);
}
static id symbolImage(const char *name) {
    id cls = CLS("UIImage");
    if (cls && responds(cls, "systemImageNamed:"))
        return ((id (*)(id, SEL, id))objc_msgSend)(cls, S("systemImageNamed:"), nsstr(name));
    return NULL;
}
static void applyGlass(id card, CGFloat w, CGFloat h, CGFloat radius, BOOL dark) {
    if (!card) return;
    id layer = M(card, "layer");
    if (layer) {
        MVD(layer, "setCornerRadius:", radius);
        MVD(layer, "setBorderWidth:", 1);
        id bc = colorRGBA(1, 1, 1, dark ? 0.35 : 0.55);
        id cg = bc ? M(bc, "CGColor") : NULL;
        if (cg && responds(layer, "setBorderColor:"))
            ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
    }
    Class gradCls = objc_getClass("CAGradientLayer");
    if (!gradCls || !layer) return;
    id grad = M((id)gradCls, "layer");
    if (!grad) return;
    MVRect(grad, "setFrame:", rectMake(0, 0, w, h));
    MVD(grad, "setCornerRadius:", radius);
    id colors = newArray();
    id c1 = M(colorRGBA(1, 1, 1, dark ? 0.10 : 0.38), "CGColor");
    id c2 = M(colorRGBA(1, 1, 1, 0.02), "CGColor");
    if (c1) arrAdd(colors, c1);
    if (c2) arrAdd(colors, c2);
    MV1(grad, "setColors:", colors);
    if (responds(layer, "insertSublayer:atIndex:"))
        ((void (*)(id, SEL, id, unsigned int))objc_msgSend)(
            layer, S("insertSublayer:atIndex:"), grad, 0);
}
// deterministic pastel from name hash (dynamic tint stand-in)
static id tintForName(id name, BOOL dark, BOOL hasWall) {
    unsigned long hash = 5381;
    id data = (name && responds(name, "UTF8String")) ? name : NULL;
    const char *s = data ? ((const char *(*)(id, SEL))objc_msgSend)(name, S("UTF8String")) : "x";
    if (s) for (int i = 0; s[i]; i++) hash = hash * 33 + (unsigned char)s[i];
    CGFloat hue = (hash % 360) / 360.0;
    // hsv -> rgb, sat 0.62 val 0.9, then lighten/darken like App grid
    CGFloat c = 0.62 * 0.9, x = c * (1 - (hue * 6 - (NSInteger)(hue * 6) > 0.5
        ? (hue * 6 - (NSInteger)(hue * 6) - 0.5) * 2
        : 1 - (hue * 6 - (NSInteger)(hue * 6)) * 2));
    if (x < 0) x = 0; if (x > c) x = c;
    CGFloat m = 0.9 - c, r = m, g = m, b = m;
    NSInteger seg = (NSInteger)(hue * 6) % 6;
    if (seg == 0) { r += c; g += x; } else if (seg == 1) { r += x; g += c; }
    else if (seg == 2) { g += c; b += x; } else if (seg == 3) { g += x; b += c; }
    else if (seg == 4) { r += x; b += c; } else { r += c; b += x; }
    if (dark) { r *= 0.62; g *= 0.62; b *= 0.62; }
    else { r += (1 - r) * 0.34; g += (1 - g) * 0.34; b += (1 - b) * 0.34; }
    return colorRGBA(r, g, b, hasWall ? (dark ? 0.38 : 0.30) : (dark ? 0.48 : 0.42));
}
// Icon-color rendering (same as App page): average color of the
// actual icon image, cached per URL so rebuilds stay cheap.
typedef void *CGColorSpaceRef_;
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
    CGContextRef_ ctx = ((CGContextRef_ (*)(void *, unsigned long, unsigned long,
        unsigned long, unsigned long, CGColorSpaceRef_, unsigned int))ctxFn)(
        px, 1, 1, 8, 4, cs, 1); // kCGImageAlphaPremultipliedLast
    if (!ctx) { if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs); return NULL; }
    ((void (*)(CGContextRef_, CGRect, CGImageRef_))drawFn)(
        ctx, rectMake(0, 0, 1, 1), cg);
    if (ctxRel) ((void (*)(CGContextRef_))ctxRel)(ctx);
    if (csRel) ((void (*)(CGColorSpaceRef_))csRel)(cs);
    if (px[3] == 0) return NULL;
    CGFloat a = px[3] / 255.0;
    CGFloat r = (px[0] / 255.0) / a, g = (px[1] / 255.0) / a, b = (px[2] / 255.0) / a;
    if (r > 1) r = 1; if (g > 1) g = 1; if (b > 1) b = 1;
    return colorRGBA(r, g, b, 1.0);
}
static id tintForIcon(id image, id cacheKey, BOOL dark, BOOL hasWall) {
    if (!image) return NULL;
    id base = NULL;
    if (cacheKey && gIconColorCache)
        base = M1(gIconColorCache, "objectForKey:", cacheKey);
    if (!base) {
        base = averageColorOfImage(image);
        if (base && cacheKey) {
            if (!gIconColorCache) gIconColorCache = retain(newDict());
            if (gIconColorCache)
                ((void (*)(id, SEL, id, id))objc_msgSend)(
                    gIconColorCache, S("setObject:forKey:"), base, cacheKey);
        }
    }
    if (!base || !responds(base, "getRed:green:blue:alpha:")) return NULL;
    CGFloat r = 0, g = 0, b = 0, a = 1;
    if (!((BOOL (*)(id, SEL, CGFloat *, CGFloat *, CGFloat *, CGFloat *))objc_msgSend)(
            base, S("getRed:green:blue:alpha:"), &r, &g, &b, &a))
        return NULL;
    CGFloat avg = (r + g + b) / 3;
    r = avg + (r - avg) * 1.75; g = avg + (g - avg) * 1.75; b = avg + (b - avg) * 1.75;
    if (r < 0) r = 0; if (r > 1) r = 1;
    if (g < 0) g = 0; if (g > 1) g = 1;
    if (b < 0) b = 0; if (b > 1) b = 1;
    if (dark) { r *= 0.62; g *= 0.62; b *= 0.62; }
    else { r += (1 - r) * 0.34; g += (1 - g) * 0.34; b += (1 - b) * 0.34; }
    return colorRGBA(r, g, b, hasWall ? (dark ? 0.38 : 0.30) : (dark ? 0.48 : 0.42));
}
static id cachedWallpaper(void) {
    if (!gWallOn) return NULL;
    if (gWallImage) return gWallImage;
    if (gWallTried) return NULL;
    gWallTried = YES;
    id path = pathJoin(pathJoin(documentsPath(), "LCSimpleGrid"), "wallpaper.png");
    id cls = CLS("UIImage");
    if (cls && path && fileExists(path) && responds(cls, "imageWithContentsOfFile:"))
        gWallImage = retain(((id (*)(id, SEL, id))objc_msgSend)(
            cls, S("imageWithContentsOfFile:"), path));
    return gWallImage;
}
static id resolveURLString(id s, id baseStr);
static NSUInteger dataLengthOf(id d) {
    return (d && responds(d, "length"))
        ? ((NSUInteger (*)(id, SEL))objc_msgSend)(d, S("length")) : 0;
}
// icon download cache (bg fetch, main-thread cache fill)
static id gIconPending = NULL; // url -> UIImage fetched
static id gIconFailed = NULL; // url -> NSNumber time of last failure
static void iconDoneCallback(void *ctx) {
    (void)ctx;
    gIconFetchScheduled = NO;
    if (!gIconCache) gIconCache = retain(newDict());
    BOOL gotNew = NO;
    BOOL fullBatch = MCount(gIconPending) >= 32;
    if (gIconPending) {
        id keys = M(gIconPending, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            id v = M1(gIconPending, "objectForKey:", k);
            if (!k) continue;
            if (v && !isKind(v, "NSNull")) {
                ((void (*)(id, SEL, id, id))objc_msgSend)(
                    gIconCache, S("setObject:forKey:"), v, k);
                gotNew = YES;
            } else {
                // remember failures: a 404 icon used to refetch and
                // trigger a full rebuild on every cycle
                if (!gIconFailed) gIconFailed = retain(newDict());
                id numCls = CLS("NSNumber");
                if (numCls && responds(numCls, "numberWithDouble:"))
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        gIconFailed, S("setObject:forKey:"),
                        ((id (*)(id, SEL, double))objc_msgSend)(
                            numCls, S("numberWithDouble:"), nowSeconds()), k);
            }
        }
        MV(gIconPending, "release");
        gIconPending = NULL;
    }
    // rebuild only when something actually arrived (was: every batch,
    // even all-failed, rebuilt all cards on the main thread)
    // Full batch: rebuild even if all failed, so the remaining
    // missing icons get scheduled (failed ones are negative-cached
    // in iconForURL and drop out of the missing list).
    if ((gotNew || fullBatch) && pageState() == 1 && gEnabled && !gNativeMode)
        rebuildContent();
}
static NSInteger dlActiveCount(void); // IPA downloads in flight
static id iconDiskPath(id url) {
    if (!url || !responds(url, "UTF8String")) return NULL;
    const char *c = ((const char *(*)(id, SEL))objc_msgSend)(url, S("UTF8String"));
    if (!c) return NULL;
    unsigned long long h = 1469598103934665603ULL;
    for (const char *q = c; *q; q++) { h ^= (unsigned char)*q; h *= 1099511628211ULL; }
    char buf[40];
    // manual hex (no variadic formatting)
    const char *hexd = "0123456789abcdef";
    for (int i = 15; i >= 0; i--) { buf[i] = hexd[h & 15]; h >>= 4; }
    buf[16] = '.'; buf[17] = 'p'; buf[18] = 'n'; buf[19] = 'g'; buf[20] = 0;
    id dir = pathJoin(prefsDir(), "icons");
    return dir ? pathJoin(dir, buf) : NULL;
}

// Downscale fetched icons on the background fetch queue (same CG
// bitmap path as the App grid): source icons arrive full-size
// (often 512-1024px) but render at card size, so caching/displaying
// them full-size cost a main-thread decode + full-size PNG encode
// and made the average-color pass draw the whole image. 144px
// matches the App-page icon cache. Already-small icons pass through.
static id downscaleIcon(id image, CGFloat maxDim) {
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
static void iconSlotCallback(void *ctx, unsigned long i) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id urls = ((id *)ctx)[0];
    id *slots = (id *)((void **)ctx)[1];
    id u = MAt(urls, i);
    id data = u ? fetchURLData(u) : NULL;
    id img = NULL;
    if (data && dataLengthOf(data) > 0 && dataLengthOf(data) <= 12000000) {
        id cls = CLS("UIImage");
        img = (cls && responds(cls, "imageWithData:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("imageWithData:"), data) : NULL;
    }
    if (img) img = downscaleIcon(img, 144);
    if (img && u) {
        // Cache as PNG: the source may serve WebP/HTML; writing the
        // raw bytes meant imageWithContentsOfFile: failed on the
        // next entry and the icon stayed a blue placeholder.
        id png = NULL;
        void *fn = dlsym((void *)-2, "UIImagePNGRepresentation");
        if (fn) png = ((id (*)(id))fn)(img);
        id dp = iconDiskPath(u);
        id fm = M(CLS("NSFileManager"), "defaultManager");
        id dir = pathJoin(prefsDir(), "icons");
        if (fm && dir && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
            ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(fm,
                S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
                dir, YES, NULL, NULL);
        id bytes = png ? png : data;
        if (dp && bytes && responds(bytes, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                bytes, S("writeToFile:atomically:"), dp, YES);
    }
    slots[i] = retain(img ? img : M(CLS("NSNull"), "null"));
    if (pool) MV(pool, "release");
}
static void iconWorkCallback(void *ctx) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id urls = (id)ctx;
    id out = retain(newDict());
    NSUInteger n = MCount(urls);
    if (n > 32) n = 32;
    // Parallel icon fetch (was 32 serial downloads per batch).
    id *slots = NULL;
    id slotBuf = slotBuffer(n, &slots);
    if (!slots) n = 0;
    void *applyFn = dlsym((void *)-2, "dispatch_apply_f");
    void *qFn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t gq = qFn
        ? ((dispatch_queue_t (*)(long, unsigned long))qFn)(0, 0) : NULL;
    if (applyFn && gq && n > 1) {
        void *actx[2] = { (void *)urls, (void *)slots };
        ((void (*)(unsigned long, dispatch_queue_t, void *,
                   void (*)(void *, unsigned long)))applyFn)(
            n, gq, actx, iconSlotCallback);
    } else {
        void *actx[2] = { (void *)urls, (void *)slots };
        for (NSUInteger i = 0; i < n; i++) iconSlotCallback(actx, i);
    }
    for (NSUInteger i = 0; i < n; i++) {
        id u = MAt(urls, i);
        if (u && slots[i]) ((void (*)(id, SEL, id, id))objc_msgSend)(
            out, S("setObject:forKey:"), slots[i], u);
        if (slots[i]) MV(slots[i], "release");
    }
    if (slotBuf) MV(slotBuf, "release");
    if (urls) MV(urls, "release");
    gIconPending = out;
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, iconDoneCallback);
}
static void scheduleIconFetch(id urls) {
    if (MCount(urls) == 0) {
        return;
    }
    // Visible cards with no cached icon fetch it in the background
    // (icon only; source data still refreshes manually). The old
    // manual-refresh-only gate meant entering a source after the
    // refresh finished left every icon a blue placeholder forever.
    // IPA download in flight: do not compete for bandwidth with
    // 32 parallel icon fetches (that visibly throttled updates).
    // Icons resume on the next rebuild after downloads finish.
    if (dlActiveCount() > 0) return;
    if (gIconFetchScheduled) return;
    gIconFetchScheduled = YES;
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    id retained = retain(urls);
    if (q) dispatch_async_f(q, retained, iconWorkCallback);
    else iconWorkCallback(retained);
}
static id iconForURL(id url, id base, id *missingOut) {
    // Resolve relative/protocol-relative icon links against the
    // source address; unresolved links used to fetch against no
    // host and fail silently.
    {
        id resolved = resolveURLString(url, base);
        if (!resolved) return NULL;
        url = asString(resolved);
        if (!url) return NULL;
    }
    if (!url || (responds(url, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(url, S("length")) == 0))
        return NULL;
    if (gIconCache) {
        id img = M1(gIconCache, "objectForKey:", url);
        if (img) return img;
    }
    {   // disk cache: show immediately, no network on entry
        id dp = iconDiskPath(url);
        id cls = CLS("UIImage");
        if (dp && cls && fileExists(dp) && responds(cls, "imageWithContentsOfFile:")) {
            id img = ((id (*)(id, SEL, id))objc_msgSend)(
                cls, S("imageWithContentsOfFile:"), dp);
            if (img) {
                if (!gIconCache) gIconCache = retain(newDict());
                ((void (*)(id, SEL, id, id))objc_msgSend)(
                    gIconCache, S("setObject:forKey:"), img, url);
                return img;
            }
        }
    }
    if (gIconFailed) {
        id ft = M1(gIconFailed, "objectForKey:", url);
        if (ft && responds(ft, "doubleValue") &&
            nowSeconds() - ((double (*)(id, SEL))objc_msgSend)(
                ft, S("doubleValue")) < 120.0)
            return NULL; // failed recently, retry after 2 min
    }
    if (missingOut && *missingOut && responds(*missingOut, "containsObject:") &&
        !((BOOL (*)(id, SEL, id))objc_msgSend)(*missingOut, S("containsObject:"), url))
        arrAdd(*missingOut, url);
    return NULL;
}

// Click animation for every button/card/pill on the source pages:
// quick press-in scale, springy release. Full-screen dim buttons
// are skipped (scaling the dim layer looks broken).
static void animatePress(id view, BOOL down) {
    if (!view) return;
    CGRect f = MRect(view, "frame");
    // Full-screen dim button in either orientation (cards are
    // <=164 tall, so this never skips a card press animation).
    if (f.size.width > 340 && f.size.height > 240) return;
    LCScaleCtx ctx; ctx.view = view; ctx.scale = down ? 0.97 : 1.0;
    ctx.alpha = 1; ctx.useAlpha = NO;
    if (nativeSpring(down ? 0.12 : 0.30, 0, down ? 1.0 : 0.72,
                     down ? 0 : 0.4, scaleInvoke, &ctx)) return;
    id uiCls = CLS("UIView");
    if (uiCls && responds(uiCls, "beginAnimations:context:"))
        ((void (*)(id, SEL, id, void *))objc_msgSend)(
            uiCls, S("beginAnimations:context:"), NULL, NULL);
    if (uiCls && responds(uiCls, "setAnimationDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            uiCls, S("setAnimationDuration:"), down ? 0.12 : 0.30);
    if (uiCls && responds(uiCls, "setAnimationBeginsFromCurrentState:"))
        MVB(uiCls, "setAnimationBeginsFromCurrentState:", YES);
    CGFloat sc = down ? 0.97 : 1.0;
    AffineTransform_ tr = {sc, 0, 0, sc, 0, 0};
    if (responds(view, "setTransform:"))
        ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
            view, S("setTransform:"), tr);
    if (uiCls && responds(uiCls, "commitAnimations")) MV(uiCls, "commitAnimations");
}
static id makeButton(id parent, CGRect frame, const char *action, NSInteger tag) {
    id cls = CLS("UIButton");
    if (!cls || !responds(cls, "buttonWithType:")) return NULL;
    id btn = ((id (*)(id, SEL, NSInteger))objc_msgSend)(cls, S("buttonWithType:"), 1);
    if (!btn) return NULL;
    MVRect(btn, "setFrame:", frame);
    MVL(btn, "setTag:", tag);
    if (action && responds(btn, "addTarget:action:forControlEvents:")) {
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper, S(action), 64);
        // press animation: touch down / up / cancel
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper,
            S("pressDown:"), 1);
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper,
            S("pressUp:"), 64 | 128 | 256);
    }
    if (parent) MV1(parent, "addSubview:", btn);
    return btn;
}
// Chrome (header buttons / search / pills): glass white only works
// over wallpaper. Without wallpaper the overlay is systemBackground
// (white in light mode) and white-alpha buttons/borders vanished.
static id chromeBg(BOOL hasWall, BOOL dark) {
    // Dark mode: dark glass so white label text stays readable
    // (white glass + white text vanished / looked ununified).
    if (hasWall) return dark ? colorRGBA(0, 0, 0, 0.38)
                              : colorRGBA(1, 1, 1, 0.45);
    id c = M(CLS("UIColor"), "secondarySystemBackgroundColor");
    return c ? c : colorRGBA(dark ? 0.18 : 0.94, dark ? 0.18 : 0.94,
                             dark ? 0.2 : 0.96, 1.0);
}
// Unselected chips inside transparent panels.
static id panelChipColor(BOOL dark) {
    return dark ? colorRGBA(1, 1, 1, 0.16) : colorRGBA(0, 0, 0, 0.08);
}
static id chromeBorder(BOOL hasWall, BOOL dark) {
    if (hasWall) return colorRGBA(1, 1, 1, dark ? 0.35 : 0.55);
    return dark ? colorRGBA(1, 1, 1, 0.28) : colorRGBA(0, 0, 0, 0.18);
}
static void stylePill(id btn, id title, BOOL filled) {
    if (!btn) return;
    if (responds(btn, "setTitle:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitle:forState:"), title, 0);
    id lbl = M(btn, "titleLabel");
    // Same font as the search field in every state: 14pt regular.
    // (filled used to be bold, so 可更新 never matched 搜索全部应用)
    id f = fontOf(14, NO);
    if (lbl && f) MV1(lbl, "setFont:", f);
    if (lbl && responds(lbl, "setAdjustsFontSizeToFitWidth:"))
        MVB(lbl, "setAdjustsFontSizeToFitWidth:", NO);
    // Actual wallpaper image, not just the preference: gWallOn can be
    // YES while the image is missing/unloaded, and white-alpha glass
    // on the white systemBackground made the pill vanish (count 0).
    BOOL hasWall = gWallOn && gWallImage != NULL;
    MV1(btn, "setBackgroundColor:", filled
        ? colorRGBA(0.04, 0.52, 1.0, 0.9)
        : chromeBg(hasWall, isDarkMode(gOverlay)));
    if (responds(btn, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitleColor:forState:"),
            filled ? M(CLS("UIColor"), "whiteColor") : labelColor(), 0);
    id layer = M(btn, "layer");
    if (layer) {
        MVD(layer, "setCornerRadius:", MRect(btn, "frame").size.height / 2);
        MVD(layer, "setBorderWidth:", 1);
        id cg = M(chromeBorder(hasWall, isDarkMode(gOverlay)), "CGColor");
        if (cg && responds(layer, "setBorderColor:"))
            ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
    }
    MVB(btn, "setClipsToBounds:", YES);
}
static BOOL queryMatches(id app) {
    if (!gQuery || (responds(gQuery, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) == 0))
        return YES;
    const char *keys[4] = {"name", "bundle", "source", "developer"};
    for (int i = 0; i < 4; i++) {
        id v = dictGet(app, keys[i]);
        if (v && responds(v, "rangeOfString:options:")) {
            // NSRange via struct return: use localizedCaseInsensitiveContainsString:
            if (responds(v, "localizedCaseInsensitiveContainsString:") &&
                ((BOOL (*)(id, SEL, id))objc_msgSend)(
                    v, S("localizedCaseInsensitiveContainsString:"), gQuery))
                return YES;
        }
    }
    return NO;
}
static void computeVisible(void) {
    if (gVisible) MV(gVisible, "release");
    gVisible = retain(newArray());
    id numCls = CLS("NSNumber");
    if (gMode == 0) {
        for (NSUInteger i = 0; i < MCount(gSources); i++) {
            id s = MAt(gSources, i);
            if (gQuery && responds(gQuery, "length") &&
                ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) > 0) {
                id nm = dictGet(s, "name");
                if (!nm || !responds(nm, "localizedCaseInsensitiveContainsString:") ||
                    !((BOOL (*)(id, SEL, id))objc_msgSend)(
                        nm, S("localizedCaseInsensitiveContainsString:"), gQuery))
                    continue;
            }
            if (numCls && responds(numCls, "numberWithInteger:"))
                arrAdd(gVisible, ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), (NSInteger)i));
        }
        return;
    }
    // apps mode: updates first, then name order as stored;
    // updates list dedupes the same IPA appearing in several sources
    id seenUpdateBundles = (gFilter == 1) ? newDict() : NULL;
    for (int pass = 0; pass < 2; pass++) {
        for (NSUInteger i = 0; i < MCount(gApps); i++) {
            id a = MAt(gApps, i);
            NSInteger st = appState(a);
            if (pass == 0 && st != 2) continue;
            if (pass == 1 && st == 2) continue;
            if (gFilter == 1 && st != 2) continue;
            if (gSourceFilter) {
                id src = dictGet(a, "source");
                if (!src || !((BOOL (*)(id, SEL, id))objc_msgSend)(
                        src, S("isEqualToString:"), gSourceFilter))
                    continue;
            }
            if (!queryMatches(a)) continue;
            // Dedupe AFTER filtering: marking a bundle seen before
            // the source/query filters hid a later same-bundle
            // record that did match (updates-page search).
            if (seenUpdateBundles) {
                id bundle = dictGet(a, "bundle");
                if (bundle && M1(seenUpdateBundles, "objectForKey:", bundle))
                    continue;
                if (bundle && responds(seenUpdateBundles, "setObject:forKey:"))
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        seenUpdateBundles, S("setObject:forKey:"), nsstr("1"), bundle);
            }
            if (numCls && responds(numCls, "numberWithInteger:"))
                arrAdd(gVisible, ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    numCls, S("numberWithInteger:"), (NSInteger)i));
        }
    }
}
// Simple display version: "v1.0.7 (8)" / "1.0.5 (6)" -> "1.0.7" /
// "1.0.5". Pure C on UTF8 bytes; no NSRange struct returns.
static id cleanVersionForDisplay(id v) {
    if (!isPlausibleVersion(v)) return nsstr("-");
    const char *s = utf8Of(v);
    if (!s) return nsstr("-");
    while (*s == ' ' || *s == '\t') s++;
    if ((*s == 'v' || *s == 'V') && s[1] >= '0' && s[1] <= '9') s++;
    char buf[64];
    int n = 0;
    while (s[n] && s[n] != '(' && s[n] != ' ' && s[n] != '\t' &&
           n < (int)sizeof(buf) - 1) {
        buf[n] = s[n];
        n++;
    }
    buf[n] = 0;
    return n > 0 ? nsstr(buf) : nsstr("-");
}
static id versionLine(id app, NSInteger st) {
    id installed = dictGet(app, "installed");
    id latest = dictGet(app, "version");
    if (!nonEmptyStr(latest) || !isPlausibleVersion(latest))
        latest = isPlausibleBuild(dictGet(app, "build"))
            ? dictGet(app, "build") : nsstr("-");
    if (!nonEmptyStr(installed) || !isPlausibleVersion(installed))
        installed = nsstr("-");
    id fmt = CLS("NSString");
    if (!fmt || !responds(fmt, "stringWithFormat:")) return latest;
    // NOTE: variadic stringWithFormat: via fixed-arg fn ptr is ABI-
    // unsafe on arm64 (learned in LCSimpleGrid); build by appending.
    id s = nsstr("");
    if (st == 0) {
        s = M1(s, "stringByAppendingString:", nsstr("\xe6\x9c\x80\xe6\x96\xb0 ")); // 最新
        s = M1(s, "stringByAppendingString:", latest ? latest : nsstr(""));
        s = M1(s, "stringByAppendingString:", nsstr(" \xc2\xb7 \xe6\x9c\xaa\xe5\xae\x89\xe8\xa3\x85")); // · 未安装
    } else if (st == 1) {
        s = M1(s, "stringByAppendingString:", nsstr("\xe5\xbd\x93\xe5\x89\x8d ")); // 当前
        s = M1(s, "stringByAppendingString:", installed ? installed : nsstr(""));
        s = M1(s, "stringByAppendingString:", nsstr(" \xc2\xb7 \xe5\xb7\xb2\xe6\x9c\x80\xe6\x96\xb0")); // · 已最新
    } else {
        // Update/ignored: just old -> new, nothing else.
        // e.g. "1.0.5 -> 1.0.7" (arrow), no labels/build numbers.
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(installed));
        s = M1(s, "stringByAppendingString:", nsstr(" \xe2\x86\x92 ")); // →
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(latest));
    }
    return s;
}

// Narrow-card version text: just the numbers, no labels to truncate.
static id versionLineCompact(id app, NSInteger st) {
    id installed = dictGet(app, "installed");
    id latest = dictGet(app, "version");
    if (!nonEmptyStr(latest) || !isPlausibleVersion(latest))
        latest = isPlausibleBuild(dictGet(app, "build"))
            ? dictGet(app, "build") : nsstr("-");
    if (nonEmptyStr(installed) && !isPlausibleVersion(installed))
        installed = nsstr("-");
    if (st == 0 || !nonEmptyStr(installed))
        return cleanVersionForDisplay(latest);
    if (st == 1) return cleanVersionForDisplay(installed);
    // Update/ignored, narrow card: same simple old -> new.
    id s = M1(cleanVersionForDisplay(installed),
              "stringByAppendingString:",
              nsstr(" \xe2\x86\x92 ")); // ->
    return M1(s, "stringByAppendingString:",
              cleanVersionForDisplay(latest));
}

// One-per-row bar: version plus an explicit installed status on
// its own line, so 是否安装 is visible at a glance (the compact
// line above dropped it). States: 0 not installed, 1 up to date,
// 2 update, 3/4 ignored, 5 installed but link broken.
static id versionLineBar(id app, NSInteger st) {
    id installed = dictGet(app, "installed");
    if (!nonEmptyStr(installed)) installed = dictGet(app, "installedVersion");
    id latest = dictGet(app, "version");
    if (!nonEmptyStr(latest) || !isPlausibleVersion(latest))
        latest = isPlausibleBuild(dictGet(app, "build"))
            ? dictGet(app, "build") : nsstr("-");
    id s = nsstr("");
    if (st == 0) {
        s = M1(s, "stringByAppendingString:", nsstr("\xe6\x9c\x80\xe6\x96\xb0 ")); // 最新
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(latest));
        s = M1(s, "stringByAppendingString:", nsstr("\n\xe6\x9c\xaa\xe5\xae\x89\xe8\xa3\x85")); // 未安装
    } else if (st == 1 || st == 5) {
        s = M1(s, "stringByAppendingString:", nsstr("\xe5\xbd\x93\xe5\x89\x8d ")); // 当前
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(installed));
        s = M1(s, "stringByAppendingString:", st == 1
            ? nsstr("\n\xe5\xb7\xb2\xe5\xae\x89\xe8\xa3\x85 \xc2\xb7 \xe5\xb7\xb2\xe6\x9c\x80\xe6\x96\xb0") // 已安装 · 已最新
            : nsstr("\n\xe5\xb7\xb2\xe5\xae\x89\xe8\xa3\x85")); // 已安装
    } else {
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(installed));
        s = M1(s, "stringByAppendingString:", nsstr(" \xe2\x86\x92 ")); // →
        s = M1(s, "stringByAppendingString:", cleanVersionForDisplay(latest));
        s = M1(s, "stringByAppendingString:", st == 2
            ? nsstr("\n\xe5\xb7\xb2\xe5\xae\x89\xe8\xa3\x85 \xc2\xb7 \xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0") // 已安装 · 可更新
            : nsstr("\n\xe5\xb7\xb2\xe5\xae\x89\xe8\xa3\x85 \xc2\xb7 \xe5\xb7\xb2\xe5\xbf\xbd\xe7\x95\xa5")); // 已安装 · 已忽略
    }
    return s;
}
static void clearSubviews(id view) {
    id subs = M(view, "subviews");
    // snapshot copy: iterate the copy, remove each — except the
    // UIRefreshControl, which lives as a scroll-view subview and
    // was being detached on every rebuild (pull never triggered)
    id copy = subs ? M(subs, "copy") : NULL;
    for (NSUInteger i = 0; i < MCount(copy); i++) {
        id sub = MAt(copy, i);
        if (isKind(sub, "UIRefreshControl")) continue;
        MV(sub, "removeFromSuperview");
    }
    if (copy) MV(copy, "release");
}
static void rebuildContent(void) {
    if (!gContentScroll || !gOverlay) return;
    ensureSourceListGesture();
    ensureSourceBackGestures();
    if (gDragSourceCard) return; // never rebuild under a drag
    if (gSourceCardViews) MV(gSourceCardViews, "release");
    gSourceCardViews = retain(newArray());
    loadPrefsOnce();
    loadLayoutOnce();
    computeVisible();
    clearSubviews(gContentScroll);
    CGRect b = MRect(gOverlay, "bounds");
    CGFloat width = b.size.width;
    BOOL dark = isDarkMode(gOverlay);
    BOOL hasWall = cachedWallpaper() != NULL;
    // Home: one source per row (horizontal bar cards).
    // Inside a source / search / updates: chosen one/two per row
    // in portrait; landscape adds two columns for wider screen.
    NSInteger cols = (gMode == 0) ? 1
        : (width > b.size.height) ? gCols + 2 : gCols;
    if (cols < 1) cols = 1;
    CGFloat gap = 12, margin = 16;
    CGFloat cardW = (width - margin * 2 - gap * (cols - 1)) / cols;
    CGFloat startX = margin;
    if (width > b.size.height && cols > 1) {
        // Landscape: center the block at portrait card width
        // instead of stretching / hugging the left half.
        CGFloat portraitW = width < b.size.height ? width
                                                   : b.size.height;
        CGFloat capW = (portraitW - margin * 2 -
                        gap * (cols - 1)) / cols;
        // cap by the 2-col portrait card width so 3/4-col
        // landscape cards stay readable, block still centered
        CGFloat cap2 = (portraitW - margin * 2 - gap) / 2;
        if (capW < cap2) capW = cap2;
        if (capW > 0 && cardW > capW) cardW = capW;
        startX = (width - (cols * cardW + gap * (cols - 1))) / 2;
        if (startX < margin) startX = margin;
    }
    BOOL narrow = (gMode == 1 && cols >= 3);
    BOOL bar = (cols == 1); // source home, or apps one-per-row
    // Taller cards so name/source/version can wrap in full
    // (no ellipsis).
    CGFloat cardH = bar ? 92 : narrow ? 164 : 128;
    id missing = newArray();
    // Source-icon fallback map (source name -> first non-empty
    // app icon in gApps order), built in ONE pass when any
    // visible source lacks its own icon. The old per-source
    // full gApps scan was O(sources x apps) on every rebuild.
    id srcIconFallback = NULL;
    if (gMode == 0) {
        BOOL needFallback = NO;
        for (NSUInteger vi = 0; vi < MCount(gVisible) && !needFallback; vi++) {
            id num = MAt(gVisible, vi);
            NSInteger idx = num ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                num, S("integerValue")) : -1;
            if (idx < 0 || idx >= (NSInteger)MCount(gSources)) continue;
            id srec = MAt(gSources, (NSUInteger)idx);
            id ic = dictGet(srec, "icon");
            if ((!ic || strLen(asString(ic)) == 0) && dictGet(srec, "name"))
                needFallback = YES;
        }
        if (needFallback) {
            srcIconFallback = newDict();
            for (NSUInteger ai = 0; ai < MCount(gApps); ai++) {
                id a = MAt(gApps, ai);
                id src = dictGet(a, "source");
                id ic = dictGet(a, "icon");
                if (!src || !ic || strLen(asString(ic)) == 0) continue;
                if (srcIconFallback &&
                    !M1(srcIconFallback, "objectForKey:", src))
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        srcIconFallback, S("setObject:forKey:"), ic, src);
            }
        }
    }
    NSUInteger total = MCount(gVisible);
    NSUInteger render = total > 120 ? 120 : total;
    for (NSUInteger vi = 0; vi < render; vi++) {
        id num = MAt(gVisible, vi);
        NSInteger idx = num ? ((NSInteger (*)(id, SEL))objc_msgSend)(num, S("integerValue")) : -1;
        if (idx < 0) continue;
        NSInteger col = (NSInteger)vi % cols;
        NSInteger row = (NSInteger)vi / cols;
        // Top inset (= header+search) already offsets content on
        // screen; cards start near content y=0 so they land just
        // below the search row, same as before.
        CGRect frame = rectMake(startX + col * (cardW + gap),
                                8 + row * (cardH + gap), cardW, cardH);
        id card = makeButton(gContentScroll, frame, "cardTapped:", idx);
        if (!card) continue;
        if (gMode == 0) arrAdd(gSourceCardViews, card);
        id name = NULL, sub = NULL, verText = NULL, iconURL = NULL, iconBase = NULL;
        NSInteger st = -1;
        if (gMode == 0) {
            id s = MAt(gSources, (NSUInteger)idx);
            name = dictGet(s, "name");
            iconURL = dictGet(s, "icon");
            iconBase = dictGet(s, "address");
            if ((!iconURL || strLen(asString(iconURL)) == 0) && name &&
                srcIconFallback)
                iconURL = M1(srcIconFallback, "objectForKey:", name);
            id count = dictGet(s, "count");
            NSInteger cnt = count ? ((NSInteger (*)(id, SEL))objc_msgSend)(count, S("integerValue")) : 0;
            sub = M1(M1(nsstr(""), "stringByAppendingString:",
                        M(count, "description") ? M(count, "description") : nsstr("0")),
                     "stringByAppendingString:",
                     nsstr(" \xe4\xb8\xaa\xe5\xba\x94\xe7\x94\xa8")); // 个应用
            (void)cnt;
            // per-source update badge (precomputed in recomputeCounts)
            id upsNum = dictGet(s, "updates");
            NSInteger ups = upsNum ? ((NSInteger (*)(id, SEL))objc_msgSend)(
                upsNum, S("integerValue")) : 0;
            if (ups > 0) {
                verText = M1(M1(nsstr("\xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0 "), // 可更新
                                "stringByAppendingString:", M(upsNum, "description")),
                             "stringByAppendingString:", nsstr(" \xe4\xb8\xaa")); // 个
                st = 2;
            }
        } else {
            id a = MAt(gApps, (NSUInteger)idx);
            name = dictGet(a, "name");
            sub = dictGet(a, "source");
            iconURL = dictGet(a, "icon");
            iconBase = dictGet(a, "sourceAddress");
            st = appState(a);
            // One-per-row bar: version + explicit 已安装/未安装
            // status line. Narrow (landscape) stays compact.
            verText = bar ? versionLineBar(a, st)
                    : narrow ? versionLineCompact(a, st)
                             : versionLine(a, st);
        }
        // Glass transparent + icon-color rendering: tint from the
        // actual icon when loaded, name-hash tint only as fallback
        // (icon not downloaded yet; next rebuild picks the real one).
        id iconImg = iconForURL(iconURL, iconBase, &missing);
        id cardTint = iconImg
            ? tintForIcon(iconImg, asString(iconURL), dark, hasWall) : NULL;
        MV1(card, "setBackgroundColor:",
            cardTint ? cardTint : tintForName(name, dark, hasWall));
        applyGlass(card, cardW, cardH, 20, dark);
        MVB(card, "setClipsToBounds:", YES);
        // icon (bar cards: larger icon, vertically centred)
        CGFloat iconSize = bar ? 52 : narrow ? 40 : 44;
        CGFloat iconY = bar ? (cardH - iconSize) / 2
                                      : narrow ? 8 : 12;
        CGFloat iconX = narrow ? (cardW - iconSize) / 2 : 12;
        id iconViewCls = CLS("UIImageView");
        id iv = iconViewCls ? M(iconViewCls, "alloc") : NULL;
        if (iv) iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            iv, S("initWithFrame:"), rectMake(iconX, iconY, iconSize, iconSize));
        if (iv) {
            MVB(iv, "setUserInteractionEnabled:", NO);
            MVL(iv, "setContentMode:", 1); // aspect fit
            if (iconImg) MV1(iv, "setImage:", iconImg);
            else {
                MV1(iv, "setBackgroundColor:", colorRGBA(1, 1, 1, 0.35));
                id sym = symbolImage("app.fill");
                if (sym) MV1(iv, "setImage:", sym);
            }
            id il = M(iv, "layer");
            if (il) MVD(il, "setCornerRadius:", bar ? 12 : 10);
            MVB(iv, "setClipsToBounds:", YES);
            MV1(card, "addSubview:", iv);
        }
        // Narrow cards (3-4 per row, App-page style): icon centred
        // on top, name below it, source below name, version at the
        // bottom. Wide cards: icon left, text right. The old code
        // fell back to full-width text at the icon's y, so the name
        // sat on top of the icon.
        CGFloat textX = narrow ? 6 : 12 + iconSize + 12;
        // Reserve only what the right-hand version/badge really
        // needs (it wraps/shrinks itself), so name+source get
        // enough width to show in full.
        CGFloat textW = narrow ? cardW - 12
            : cardW - textX - ((gMode == 0) ? 116 : bar ? 138 : 10);
        if (!narrow && textW < 40) { textX = 12; textW = cardW - 24; }
        CGFloat nameY = bar ? 10 : narrow ? 52 : 10;
        CGFloat nameH = bar ? 42 : narrow ? 48 : 38;
        id nameLbl = makeLabel(card, name, rectMake(textX, nameY, textW, nameH),
                               bar ? 17 : narrow ? 13 : 15,
                               YES, labelColor());
        fullText(nameLbl, narrow ? 3 : 2);
        if (hasWall) applyTextShadow(nameLbl, dark);
        if (narrow && responds(nameLbl, "setTextAlignment:"))
            MVL(nameLbl, "setTextAlignment:", 1); // centre
        MVB(nameLbl, "setUserInteractionEnabled:", NO);
        id subLbl = makeLabel(card, sub,
                              rectMake(textX, nameY + nameH + 2,
                                       textW, 30),
                              narrow ? 12 : 13, NO, secondaryColor());
        fullText(subLbl, 2);
        if (hasWall) applyTextShadow(subLbl, dark);
        if (narrow && responds(subLbl, "setTextAlignment:"))
            MVL(subLbl, "setTextAlignment:", 1);
        MVB(subLbl, "setUserInteractionEnabled:", NO);
        if (gMode == 0) {
            // chevron on the right, like the original source list
            id chev = symbolImage("chevron.right");
            if (chev) {
                id cvCls = CLS("UIImageView");
                id cv = cvCls ? M(cvCls, "alloc") : NULL;
                if (cv) cv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    cv, S("initWithFrame:"),
                    rectMake(cardW - 30, (cardH - 18) / 2, 12, 18));
                if (cv) {
                    MV1(cv, "setImage:", chev);
                    MVL(cv, "setContentMode:", 1);
                    MV1(cv, "setTintColor:", secondaryColor());
                    MVB(cv, "setUserInteractionEnabled:", NO);
                    MV1(card, "addSubview:", cv);
                }
            }
        }
        if (verText) {
            id vColor = (st == 2) ? colorRGBA(1.0, 0.45, 0.0, 1.0)
                                   : secondaryColor();
            id vLbl = bar
                ? makeLabel(card, verText,
                            (gMode == 0)
                                ? rectMake(cardW - 112, (cardH - 44) / 2, 76, 44)
                                : rectMake(cardW - 134, (cardH - 56) / 2, 118, 56),
                            12, st == 2, vColor)
                : makeLabel(card, verText,
                            rectMake(6, cardH - 30, cardW - 12, 28),
                            narrow ? 11 : 12, st == 2, vColor);
            fullText(vLbl, bar ? 3 : 2);
            if (hasWall) applyTextShadow(vLbl, dark);
            if (responds(vLbl, "setTextAlignment:"))
                MVL(vLbl, "setTextAlignment:",
                    bar ? 2 : narrow ? 1 : 0);
            MVB(vLbl, "setUserInteractionEnabled:", NO);
            if (st == 2) {
                // update badge dot
                id dotCls = CLS("UIView");
                id dot = dotCls ? M(dotCls, "alloc") : NULL;
                if (dot) dot = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    dot, S("initWithFrame:"), rectMake(cardW - 20, 10, 10, 10));
                if (dot) {
                    MV1(dot, "setBackgroundColor:", colorRGBA(1.0, 0.3, 0.0, 1.0));
                    id dl = M(dot, "layer");
                    if (dl) MVD(dl, "setCornerRadius:", 5);
                    MVB(dot, "setUserInteractionEnabled:", NO);
                    MV1(card, "addSubview:", dot);
                }
            }
        }
        // Long press: apps = ignore menu at the threshold; sources
        // = delete choice pops at the threshold (delete switch)
        // and/or drag to reorder (reorder switch), each gated
        // separately like the App page.
        if (gMode == 1) { // apps only; source list: overlay gesture
            Class lpCls = objc_getClass("UILongPressGestureRecognizer");
            if (lpCls) {
                id lp = M((id)lpCls, "alloc");
                if (lp && responds(lp, "initWithTarget:action:"))
                    lp = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                        lp, S("initWithTarget:action:"), gHelper, S("cardLongPressed:"));
                if (lp) {
                    MVL(lp, "setTag:", idx);
                    if (responds(lp, "setMinimumPressDuration:"))
                        ((void (*)(id, SEL, double))objc_msgSend)(
                            lp, S("setMinimumPressDuration:"), 0.9); // app cards: always anti-mistouch; jiggle is source-list only
                    MVB(lp, "setCancelsTouchesInView:", YES);
                    MVB(lp, "setDelaysTouchesBegan:", NO);
                    if (responds(lp, "setAllowableMovement:"))
                        ((void (*)(id, SEL, double))objc_msgSend)(
                            lp, S("setAllowableMovement:"), 24);
                    MV1(card, "addGestureRecognizer:", lp);
                }
            }
        }
    }
    NSInteger rows = render ? (NSInteger)((render + cols - 1) / cols) : 0;
    CGFloat contentH = 8 + rows * (cardH + gap) + 120;
    if (total == 0) {
        // Contextual empty state: "no cache" only when we truly
        // have no data; after a refresh the updates page says
        // "no updates" instead of pretending nothing was loaded.
        BOOL haveData = MCount(gApps) > 0 || MCount(gSources) > 0;
        id msg = (gLoading || gManualRefreshing)
            ? nsstr("\xe5\x88\xb7\xe6\x96\xb0\xe4\xb8\xad\xe2\x80\xa6")
            : (gMode == 1 && gFilter == 1 && haveData)
            ? nsstr("\xe6\x9a\x82\xe6\x97\xa0\xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0\xe5\xba\x94\xe7\x94\xa8")
            : (gMode == 1 && haveData)
            ? nsstr("\xe6\x9a\x82\xe6\x97\xa0\xe5\xba\x94\xe7\x94\xa8")
            : nsstr("\xe6\x9a\x82\xe6\x97\xa0\xe7\xbc\x93\xe5\xad\x98\xef\xbc\x8c\xe7\x82\xb9\xe5\xb7\xa6\xe4\xb8\x8a\xe8\xa7\x92\xe5\x88\xb7\xe6\x96\xb0");
        id lbl = makeLabel(gContentScroll, msg,
                           rectMake(16, 40, width - 32, 24), 14, NO, secondaryColor());
        if (responds(lbl, "setTextAlignment:")) MVL(lbl, "setTextAlignment:", 1);
        // viewport-taller incl. top inset so pull works empty too
        contentH = b.size.height - gContentTop + 1;
        if (contentH < 1) contentH = 1;
        MVB(gContentScroll, "setAlwaysBounceVertical:", YES);
        MVB(gContentScroll, "setBounces:", YES);
    } else if (total > render) {
        id lbl = makeLabel(gContentScroll,
            nsstr("\xe5\x86\x85\xe5\xae\xb9\xe8\xbe\x83\xe5\xa4\x9a\xef\xbc\x8c\xe7\x94\xa8\xe6\x90\x9c\xe7\xb4\xa2\xe7\xbc\xa9\xe5\xb0\x8f\xe8\x8c\x83\xe5\x9b\xb4"), // 内容较多，用搜索缩小范围
            rectMake(16, contentH - 110, width - 32, 24), 12, NO, secondaryColor());
        if (responds(lbl, "setTextAlignment:")) MVL(lbl, "setTextAlignment:", 1);
    }
    if (responds(gContentScroll, "setContentSize:")) {
        CGSize cs; cs.width = width; cs.height = contentH;
        ((void (*)(id, SEL, CGSize))objc_msgSend)(gContentScroll, S("setContentSize:"), cs);
    }
    scheduleIconFetch(missing);
    // Jiggle belongs to the source list only: re-assert it there,
    // exit it the moment an app list (source/search/updates) shows.
    if (gSourceJiggle && gMode == 0) setSourceJiggle(YES);
    else if (gSourceJiggle) setSourceJiggle(NO);
    if (gAnimateNextContent) {
        // Page-enter click animation: cards fade/slide in staggered.
        gAnimateNextContent = NO;
        id subs = M(gContentScroll, "subviews");
        NSInteger shown = 0;
        for (NSUInteger i = 0; i < MCount(subs) && shown < 24; i++) {
            id sub = MAt(subs, i);
            if (!isKind(sub, "UIButton")) continue;
            MVD(sub, "setAlpha:", 0);
            AffineTransform_ tr = {1, 0, 0, 1, 0, 10};
            if (responds(sub, "setTransform:"))
                ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                    sub, S("setTransform:"), tr);
            LCPanelCtx sctx; sctx.view = sub;
            if (nativeSpring(0.32, shown * 0.012, 0.92, 0.1,
                             panelInvoke, &sctx)) { shown++; continue; }
            id uiCls = CLS("UIView");
            if (uiCls && responds(uiCls, "beginAnimations:context:"))
                ((void (*)(id, SEL, id, void *))objc_msgSend)(
                    uiCls, S("beginAnimations:context:"), NULL, NULL);
            if (uiCls && responds(uiCls, "setAnimationDuration:"))
                ((void (*)(id, SEL, double))objc_msgSend)(
                    uiCls, S("setAnimationDuration:"), 0.30);
            if (uiCls && responds(uiCls, "setAnimationDelay:"))
                ((void (*)(id, SEL, double))objc_msgSend)(
                    uiCls, S("setAnimationDelay:"), shown * 0.01);
            MVD(sub, "setAlpha:", 1);
            AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
            if (responds(sub, "setTransform:"))
                ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                    sub, S("setTransform:"), idtr);
            if (uiCls && responds(uiCls, "commitAnimations"))
                MV(uiCls, "commitAnimations");
            shown++;
        }
    }
}

// ---- panels (settings / detail) ----
static id makePanel(CGFloat height) {
    id view = hostView();
    if (!view) {
        // No host: never leave a stale grey dim on the old view.
        if (gPanelView) MVB(gPanelView, "setHidden:", YES);
        return NULL;
    }
    CGRect b = MRect(view, "bounds");
    if (b.size.width < 80 || b.size.height < 80) {
        if (gPanelView) MVB(gPanelView, "setHidden:", YES);
        return NULL;
    }
    // Search keyboard sits above the panel and covers its lower
    // buttons; panels always open with the keyboard down.
    // (showAddSource re-focuses its own field afterwards.)
    if (gSearchField) MV(gSearchField, "resignFirstResponder");
    if (!gPanelView) {
        id cls = CLS("UIView");
        gPanelView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"), b)) : NULL;
    }
    if (!gPanelView) return NULL;
    clearSubviews(gPanelView);
    MVB(gPanelView, "setUserInteractionEnabled:", YES);
    MVRect(gPanelView, "setFrame:", b);
    MV1(gPanelView, "setBackgroundColor:", colorRGBA(0, 0, 0, 0.35));
    makeButton(gPanelView, b, "panelClose:", 0); // tap outside to close
    if (M(gPanelView, "superview") != view) {
        MV(gPanelView, "removeFromSuperview");
        MV1(view, "addSubview:", gPanelView);
    }
    CGFloat pw = 320;
    if (pw > b.size.width - 32) pw = b.size.width - 32;
    CGFloat ph = height;
    if (ph > b.size.height - 80) ph = b.size.height - 80;
    id panelCls = CLS("UIView");
    id panel = panelCls ? ((id (*)(id, SEL, CGRect))objc_msgSend)(
        M(panelCls, "alloc"), S("initWithFrame:"),
        rectMake((b.size.width - pw) / 2, (b.size.height - ph) / 2, pw, ph)) : NULL;
    if (!panel) {
        // Dim was already cleared/rebuilt above: hide it rather
        // than leaving a grey layer with no panel on it.
        MVB(gPanelView, "setHidden:", YES);
        return NULL;
    }
    BOOL dark = isDarkMode(view);
    // Frosted, slightly translucent: real blur + light tint,
    // wallpaper shows through blurred; dark frost + white text /
    // light frost + black text. Fallback: translucent glass.
    BOOL frosted = NO;
    {
        id blurCls = CLS("UIBlurEffect");
        id fxCls = CLS("UIVisualEffectView");
        if (blurCls && fxCls && responds(blurCls, "effectWithStyle:")) {
            // UIBlurEffectStyleSystemThinMaterialDark=17 / Light=12
            id effect = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                blurCls, S("effectWithStyle:"), dark ? 17 : 12);
            id fx = effect ? M(fxCls, "alloc") : NULL;
            if (fx && responds(fx, "initWithEffect:")) {
                fx = ((id (*)(id, SEL, id))objc_msgSend)(
                    fx, S("initWithEffect:"), effect);
                if (fx) {
                    MVRect(fx, "setFrame:", rectMake(0, 0, pw, ph));
                    MVL(fx, "setAutoresizingMask:", 18);
                    MVB(fx, "setUserInteractionEnabled:", NO);
                    id fxLayer = M(fx, "layer");
                    if (fxLayer) {
                        MVD(fxLayer, "setCornerRadius:", 20);
                        MVB(fxLayer, "setMasksToBounds:", YES);
                    }
                    MV1(panel, "addSubview:", fx);
                    MV(fx, "release");
                    frosted = YES;
                }
            }
        }
    }
    MV1(panel, "setBackgroundColor:", frosted
        ? (dark ? colorRGBA(0.05, 0.05, 0.07, 0.30)
                : colorRGBA(1, 1, 1, 0.28))
        : (dark ? colorRGBA(0.08, 0.08, 0.10, 0.42)
                : colorRGBA(1, 1, 1, 0.45)));
    applyGlass(panel, pw, ph, 20, dark);
    MVB(panel, "setClipsToBounds:", YES);
    BOOL panelWasHidden = MB(gPanelView, "isHidden");
    MV1(gPanelView, "addSubview:", panel);
    MVB(gPanelView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gPanelView);
    // Panel click animation: fade + slight scale-in. Redraws of an
    // already-open panel (switch/segment taps) skip it so clicks
    // respond instantly instead of replaying the entrance.
    if (!panelWasHidden && !gForcePanelAnim) return panel;
    gForcePanelAnim = NO;
    MVD(panel, "setAlpha:", 0);
    { AffineTransform_ tr = {0.96, 0, 0, 0.96, 0, 0};
      if (responds(panel, "setTransform:"))
          ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
              panel, S("setTransform:"), tr); }
    { LCPanelCtx pctx; pctx.view = panel;
      if (nativeSpring(0.34, 0, 0.86, 0.2, panelInvoke, &pctx))
          return panel;
      id uiCls = CLS("UIView");
      if (uiCls && responds(uiCls, "beginAnimations:context:"))
          ((void (*)(id, SEL, id, void *))objc_msgSend)(
              uiCls, S("beginAnimations:context:"), NULL, NULL);
      if (uiCls && responds(uiCls, "setAnimationDuration:"))
          ((void (*)(id, SEL, double))objc_msgSend)(
              uiCls, S("setAnimationDuration:"), 0.34);
      MVD(panel, "setAlpha:", 1);
      AffineTransform_ tr = {1, 0, 0, 1, 0, 0};
      if (responds(panel, "setTransform:"))
          ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
              panel, S("setTransform:"), tr);
      if (uiCls && responds(uiCls, "commitAnimations"))
          MV(uiCls, "commitAnimations"); }
    return panel;
}
static id panelButton(id panel, id title, CGFloat y, const char *action, NSInteger tag) {
    CGRect pb = MRect(panel, "bounds");
    id btn = makeButton(panel, rectMake(16, y, pb.size.width - 32, 44), action, tag);
    if (btn) {
        MV1(btn, "setBackgroundColor:", colorRGBA(0.5, 0.5, 0.5, 0.15));
        if (responds(btn, "setTitle:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                btn, S("setTitle:forState:"), title, 0);
        if (responds(btn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                btn, S("setTitleColor:forState:"), labelColor(), 0);
        id lbl = M(btn, "titleLabel");
        // Bold like the App-page menu: regular weight is too faint
        // on the frosted panel.
        id f = fontOf(15, YES);
        if (lbl && f) MV1(lbl, "setFont:", f);
        fullButtonTitle(btn);
        id layer = M(btn, "layer");
        if (layer) MVD(layer, "setCornerRadius:", 12);
        MVB(btn, "setClipsToBounds:", YES);
    }
    return btn;
}
// Close/cancel titles enlarged to 20pt bold, matching the
// App-page settings close button (no icon).
static id enlargeCloseTitle(id btn) {
    id lbl = btn ? M(btn, "titleLabel") : NULL;
    id f = fontOf(20, YES);
    if (lbl && f) MV1(lbl, "setFont:", f);
    return btn;
}
static void showSettings(void);
static void showDetail(NSInteger idx) {
    gForcePanelAnim = YES;
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    id a = MAt(gApps, (NSUInteger)idx);
    NSInteger st = appState(a);
    id panel = makePanel(540);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    fullText(makeLabel(panel, dictGet(a, "name"),
              rectMake(16, 14, pb.size.width - 32, 46),
              19, YES, labelColor()), 2);
    fullText(makeLabel(panel, dictGet(a, "source"),
              rectMake(16, 62, pb.size.width - 32, 32),
              13, NO, secondaryColor()), 2);
    id vColor = (st == 2) ? colorRGBA(1.0, 0.45, 0.0, 1.0) : secondaryColor();
    fullText(makeLabel(panel, versionLine(a, st),
              rectMake(16, 96, pb.size.width - 32, 36),
              15, st == 2, vColor), 2);
    fullText(makeLabel(panel, dictGet(a, "bundle"),
              rectMake(16, 134, pb.size.width - 32, 30),
              11, NO, secondaryColor()), 2);
    id summary = nonEmptyStr(dictGet(a, "linkBroken"))
        ? appendStr(nsstr("源链接已失效："), dictGet(a, "linkBroken"))
        : dictGet(a, "summary");
    if (summary && responds(summary, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(summary, S("length")) > 0) {
        id lbl = makeLabel(panel, summary, rectMake(16, 166, pb.size.width - 32, 44),
                           12, NO, secondaryColor());
        fullText(lbl, 3);
    }
    CGFloat y = 218;
    // Always show install/update: records from network/cache have no
    // LCSVApp object (NSNull), so gating on appObj hid the button and
    // tapping did nothing. installAppAtIndex constructs one.
    panelButton(panel, st == 0
        ? nsstr("\xe5\xae\x89\xe8\xa3\x85")          // 安装
        : nsstr("\xe6\x9b\xb4\xe6\x96\xb0"),         // 更新
        y, "detailInstall:", idx), y += 54;
    if (st == 2 || st == 3)
        panelButton(panel,
            nsstr("\xe5\xbf\xbd\xe7\x95\xa5\xe6\xad\xa4\xe7\x89\x88\xe6\x9c\xac\xe6\x9b\xb4\xe6\x96\xb0"), // 忽略此版本更新
            y, "detailIgnore:", idx), y += 54;
    if (st == 2 || st == 3)
        panelButton(panel,
            nsstr("\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5\xe6\x9b\xb4\xe6\x96\xb0"), // 永久忽略更新
            y, "detailIgnoreForever:", idx), y += 54;
    if (st == 3 || st == 4)
        panelButton(panel,
            st == 4
            ? nsstr("\xe5\x8f\x96\xe6\xb6\x88\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5") // 取消永久忽略
            : nsstr("\xe5\x8f\x96\xe6\xb6\x88\xe5\xbf\xbd\xe7\x95\xa5\xe6\xad\xa4\xe7\x89\x88\xe6\x9c\xac"), // 取消忽略此版本
            y, "detailUnignore:", idx), y += 54;
    panelButton(panel,
        nsstr("\xe5\x9c\xa8\xe5\x8e\x9f\xe7\x89\x88\xe4\xb8\xad\xe6\x89\x93\xe5\xbc\x80"), // 在原版中打开
        y, "detailNative:", idx), y += 54;
    enlargeCloseTitle(panelButton(panel, nsstr("\xe5\x85\xb3\xe9\x97\xad"), y, "panelClose:", 0)); // 关闭
}
// Update menu (tap in updates list / long-press): update /
// ignore this version / ignore forever / cancel.
static void showIgnoreMenu(NSInteger idx) {
    gForcePanelAnim = YES;
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    id a = MAt(gApps, (NSUInteger)idx);
    NSInteger st = appState(a);
    if (st != 2 && st != 3 && st != 4) { showDetail(idx); return; }
    id panel = makePanel(430);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    fullText(makeLabel(panel, dictGet(a, "name"),
              rectMake(16, 14, pb.size.width - 32, 46),
              19, YES, labelColor()), 2);
    id vColor = (st == 2) ? colorRGBA(1.0, 0.45, 0.0, 1.0) : secondaryColor();
    fullText(makeLabel(panel, versionLine(a, st),
              rectMake(16, 62, pb.size.width - 32, 36),
              15, st == 2, vColor), 2);
    CGFloat y = 106;
    panelButton(panel, nsstr("\xe6\x9b\xb4\xe6\x96\xb0"), // 更新
        y, "detailInstall:", idx), y += 54;
    if (st == 2 || st == 3) {
        panelButton(panel,
            nsstr("\xe5\xbf\xbd\xe7\x95\xa5\xe6\xad\xa4\xe7\x89\x88\xe6\x9c\xac\xe6\x9b\xb4\xe6\x96\xb0"), // 忽略此版本更新
            y, "detailIgnore:", idx), y += 54;
        panelButton(panel,
            nsstr("\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5\xe6\x9b\xb4\xe6\x96\xb0"), // 永久忽略更新
            y, "detailIgnoreForever:", idx), y += 54;
    }
    if (st == 3 || st == 4)
        panelButton(panel,
            st == 4
            ? nsstr("\xe5\x8f\x96\xe6\xb6\x88\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5") // 取消永久忽略
            : nsstr("\xe5\x8f\x96\xe6\xb6\x88\xe5\xbf\xbd\xe7\x95\xa5\xe6\xad\xa4\xe7\x89\x88\xe6\x9c\xac"), // 取消忽略此版本
            y, "detailUnignore:", idx), y += 54;
    enlargeCloseTitle(panelButton(panel, nsstr("\xe5\x8f\x96\xe6\xb6\x88"), y, "panelClose:", 0)); // 取消
}
static void addRowIcon(id panel, const char *symbol, CGFloat y) {
    id img = symbolImage(symbol);
    if (!img) return;
    id cls = CLS("UIImageView");
    id iv = cls ? M(cls, "alloc") : NULL;
    if (!iv) return;
    iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        iv, S("initWithFrame:"), rectMake(16, y + 5, 22, 22));
    if (!iv) return;
    MV1(iv, "setImage:", img);
    MVL(iv, "setContentMode:", 1);
    MV1(iv, "setTintColor:", labelColor());
    MVB(iv, "setUserInteractionEnabled:", NO);
    MV1(panel, "addSubview:", iv);
}
static id addSwitchRow(id panel, const char *symbol, id title, CGFloat y,
                       BOOL on, const char *action) {
    CGRect pb = MRect(panel, "bounds");
    addRowIcon(panel, symbol, y);
    makeLabel(panel, title, rectMake(48, y, pb.size.width - 48 - 80, 32),
              15, NO, labelColor());
    id cls = CLS("UISwitch");
    id sw = cls ? M(cls, "alloc") : NULL;
    if (!sw) return NULL;
    sw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        sw, S("initWithFrame:"), rectMake(pb.size.width - 16 - 51, y, 51, 31));
    if (!sw) return NULL;
    MVB(sw, "setOn:", on);
    if (responds(sw, "addTarget:action:forControlEvents:"))
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            sw, S("addTarget:action:forControlEvents:"), gHelper, S(action), 4096);
    MV1(panel, "addSubview:", sw);
    return sw;
}
static id addIconButton(id panel, id title, const char *symbol, CGRect frame,
                        const char *action, NSInteger tag) {
    id btn = makeButton(panel, frame, action, tag);
    if (!btn) return NULL;
    MV1(btn, "setBackgroundColor:", panelChipColor(isDarkMode(panel)));
    if (responds(btn, "setTitle:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitle:forState:"), title, 0);
    if (responds(btn, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitleColor:forState:"), labelColor(), 0);
    id img = symbol ? symbolImage(symbol) : NULL;
    if (img && responds(btn, "setImage:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setImage:forState:"), img, 0);
    id lbl = M(btn, "titleLabel");
    id f = fontOf(13, NO);
    if (lbl && f) MV1(lbl, "setFont:", f);
    fullButtonTitle(btn);
    id layer = M(btn, "layer");
    if (layer) MVD(layer, "setCornerRadius:", 10);
    MVB(btn, "setClipsToBounds:", YES);
    return btn;
}
// ---- source management: add / delete / reorder ----
// The host persists subscribed sources as an array of URL strings
// in NSUserDefaults LCAltStoreSourceURLs (add appends, delete
// removes, reorder rewrites order) and caches each source JSON at
// Library/Caches/AltStoreSourceCache/SHA256(address).json. Mirror
// exactly that so the native page and this grid stay in sync.
static void sha256Bytes(const unsigned char *data, unsigned long len,
                        unsigned char out[32]) {
    static const unsigned int K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    unsigned int h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                         0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    unsigned long long bitLen = (unsigned long long)len * 8;
    unsigned long padded = ((len + 9 + 63) / 64) * 64;
    for (unsigned long off = 0; off < padded; off += 64) {
        unsigned int w[64];
        for (int i = 0; i < 16; i++) {
            unsigned int v = 0;
            for (int j = 0; j < 4; j++) {
                unsigned long idx = off + i * 4 + j;
                unsigned char byte = 0;
                if (idx < len) byte = data[idx];
                else if (idx == len) byte = 0x80;
                else if (idx >= padded - 8)
                    byte = (unsigned char)(bitLen >> ((padded - 1 - idx) * 8));
                v = (v << 8) | byte;
            }
            w[i] = v;
        }
        for (int i = 16; i < 64; i++) {
            unsigned int x = w[i - 15], y = w[i - 2];
            unsigned int s0 = ((x >> 7) | (x << 25)) ^ ((x >> 18) | (x << 14)) ^ (x >> 3);
            unsigned int s1 = ((y >> 17) | (y << 15)) ^ ((y >> 19) | (y << 13)) ^ (y >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        unsigned int a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            unsigned int S1 = ((e >> 6) | (e << 26)) ^ ((e >> 11) | (e << 21)) ^ ((e >> 25) | (e << 7));
            unsigned int ch = (e & f) ^ (~e & g);
            unsigned int t1 = hh + S1 + ch + K[i] + w[i];
            unsigned int S0 = ((a >> 2) | (a << 30)) ^ ((a >> 13) | (a << 19)) ^ ((a >> 22) | (a << 10));
            unsigned int maj = (a & b) ^ (a & c) ^ (b & c);
            unsigned int t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 4; j++)
            out[i * 4 + j] = (unsigned char)(h[i] >> (24 - j * 8));
}
static id sourceCachePath(id address, const char *dirName) {
    const char *utf8 = utf8Of(address);
    if (!utf8) return NULL;
    unsigned long len = 0;
    while (utf8[len]) len++;
    unsigned char digest[32];
    sha256Bytes((const unsigned char *)utf8, len, digest);
    static const char hex[] = "0123456789abcdef";
    char name[70];
    for (int i = 0; i < 32; i++) {
        name[i * 2] = hex[digest[i] >> 4];
        name[i * 2 + 1] = hex[digest[i] & 15];
    }
    name[64] = '.'; name[65] = 'j'; name[66] = 's'; name[67] = 'o';
    name[68] = 'n'; name[69] = 0;
    return pathJoin(pathJoin(cachesPath(), dirName), name);
}
static void writeSourceCache(id address, id data) {
    if (!address || !data) return;
    id path = sourceCachePath(address, "AltStoreSourceCache");
    if (!path) return;
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id dir = M(path, "stringByDeletingLastPathComponent");
    if (fm && dir && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(
            fm, S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            dir, YES, NULL, NULL);
    if (responds(data, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            data, S("writeToFile:atomically:"), path, YES);
}
static void deleteSourceCache(id address) {
    if (!address) return;
    const char *dirs[2] = {"AltStoreSourceCache", "LCSourceView"};
    id fm = M(CLS("NSFileManager"), "defaultManager");
    for (int i = 0; i < 2; i++) {
        id path = sourceCachePath(address, dirs[i]);
        if (fm && path && responds(fm, "removeItemAtPath:error:"))
            ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(
                fm, S("removeItemAtPath:error:"), path, NULL);
    }
}
static id storedSourceAddresses(void) {
    id out = newArray();
    id defs = M(CLS("NSUserDefaults"), "standardUserDefaults");
    id stored = defs ? M1(defs, "objectForKey:", nsstr("LCAltStoreSourceURLs")) : NULL;
    if (isKind(stored, "NSArray"))
        for (NSUInteger i = 0; i < MCount(stored); i++) {
            id a = asString(MAt(stored, i));
            if (a && strLen(a) > 0) arrAdd(out, a);
        }
    return out;
}
static void writeStoredSourceAddresses(id list) {
    id defs = M(CLS("NSUserDefaults"), "standardUserDefaults");
    if (!defs) return;
    if (responds(defs, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            defs, S("setObject:forKey:"), list, nsstr("LCAltStoreSourceURLs"));
    MV(defs, "synchronize");
}
// Reorder: defaults order follows the visible source order;
// subscribed addresses not currently listed keep their place after.
static void persistSourceOrder(void) {
    id stored = storedSourceAddresses();
    id ordered = newArray();
    for (NSUInteger i = 0; i < MCount(gSources); i++) {
        id addr = dictGet(MAt(gSources, i), "address");
        if (addr && addressListContains(stored, addr) &&
            !addressListContains(ordered, addr))
            arrAdd(ordered, normalizeAddress(addr));
    }
    for (NSUInteger i = 0; i < MCount(stored); i++) {
        id a = MAt(stored, i);
        if (!addressListContains(ordered, a)) arrAdd(ordered, a);
    }
    writeStoredSourceAddresses(ordered);
}
static void markSourceRemoved(id address, id name, BOOL markName) {
    if (!gRemovedSourceAddresses) gRemovedSourceAddresses = retain(newDict());
    if (!gRemovedSourceNames) gRemovedSourceNames = retain(newDict());
    id key = canonicalAddressKey(address);
    if (key && responds(gRemovedSourceAddresses, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            gRemovedSourceAddresses, S("setObject:forKey:"), nsstr("1"), key);
    if (markName && name && responds(gRemovedSourceNames, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            gRemovedSourceNames, S("setObject:forKey:"), nsstr("1"), name);
}
static void clearSourceRemoved(id address, id name) {
    id key = canonicalAddressKey(address);
    if (key && gRemovedSourceAddresses)
        MV1(gRemovedSourceAddresses, "removeObjectForKey:", key);
    if (name && gRemovedSourceNames)
        MV1(gRemovedSourceNames, "removeObjectForKey:", name);
}
static id normalizeSourceInput(id raw) {
    id t = raw ? asString(raw) : NULL;
    if (!t) return NULL;
    id ws = M(CLS("NSCharacterSet"), "whitespaceAndNewlineCharacterSet");
    if (ws && responds(t, "stringByTrimmingCharactersInSet:"))
        t = M1(t, "stringByTrimmingCharactersInSet:", ws);
    if (!t || strLen(t) == 0) return NULL;
    // altstore://source?url=<encoded> / sidestore://source?url=...
    if (responds(t, "rangeOfString:") &&
        (strEq(safeSubstringTo(t, 11), "altstore://") ||
         strEq(safeSubstringTo(t, 12), "sidestore://"))) {
        const char *utf8 = utf8Of(t);
        const char *u = utf8 ? strstr(utf8, "url=") : NULL;
        if (!u) return NULL;
        t = nsstr(u + 4);
        // strip any following &param
        const char *u2 = utf8Of(t);
        const char *amp = NULL;
        if (u2) for (const char *q = u2; *q; q++)
            if (*q == '&') { amp = q; break; }
        if (amp) t = safeSubstringTo(t, (NSUInteger)(amp - u2));
        if (responds(t, "stringByRemovingPercentEncoding")) {
            id dec = M(t, "stringByRemovingPercentEncoding");
            if (dec) t = dec;
        }
    }
    if (strEq(safeSubstringTo(t, 1), "/"))
        t = M1(nsstr("file://"), "stringByAppendingString:", t);
    t = normalizeAddress(t);
    if (!t) return NULL;
    id urlCls = CLS("NSURL");
    id url = (urlCls && responds(urlCls, "URLWithString:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(urlCls, S("URLWithString:"), t) : NULL;
    if (!url) return NULL;
    id scheme = M(url, "scheme");
    if (!strEq(scheme, "http") && !strEq(scheme, "https") &&
        !strEq(scheme, "file"))
        return NULL;
    if (!strEq(scheme, "file") && strLen(M(url, "host")) == 0) return NULL;
    id abs = M(url, "absoluteString");
    return abs ? abs : t;
}
static void showDeleteSourceConfirm(NSInteger idx) {
    gForcePanelAnim = YES;
    if (idx < 0 || idx >= (NSInteger)MCount(gSources)) return;
    id sd = MAt(gSources, (NSUInteger)idx);
    if (gPendingDeleteSource) MV(gPendingDeleteSource, "release");
    gPendingDeleteSource = retain(sd);
    id panel = makePanel(300);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    makeLabel(panel, nsstr("删除源"),
              rectMake(16, 16, pb.size.width - 32, 26), 17, YES, labelColor());
    fullText(makeLabel(panel, dictGet(sd, "name"),
              rectMake(16, 50, pb.size.width - 32, 30), 15, YES, labelColor()), 2);
    fullText(makeLabel(panel, dictGet(sd, "address"),
              rectMake(16, 84, pb.size.width - 32, 44), 12, NO, secondaryColor()), 3);
    fullText(makeLabel(panel,
              nsstr("只删除这个源，不会删除已安装的软件。"),
              rectMake(16, 132, pb.size.width - 32, 30), 13, NO, secondaryColor()), 2);
    id del = panelButton(panel, nsstr("删除源"), 176, "deleteSourceConfirm:", idx);
    if (del && responds(del, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            del, S("setTitleColor:forState:"),
            M(CLS("UIColor"), "systemRedColor"), 0);
    if (del) MV1(del, "setBackgroundColor:", colorRGBA(1.0, 0.23, 0.19, 0.16));
    enlargeCloseTitle(panelButton(panel, nsstr("取消"), 230, "panelClose:", 0));
}
static void deletePendingSource(void) {
    id sd = gPendingDeleteSource;
    if (!sd) return;
    id name = dictGet(sd, "name");
    id address = dictGet(sd, "address");
    // 1) unsubscribe in defaults (host source of truth)
    id stored = storedSourceAddresses();
    id kept = newArray();
    for (NSUInteger i = 0; i < MCount(stored); i++) {
        id a = MAt(stored, i);
        if (address && addressListContains(
                ({ id one = newArray(); arrAdd(one, address); one; }), a))
            continue;
        arrAdd(kept, a);
    }
    writeStoredSourceAddresses(kept);
    deleteSourceCache(address);
    // 2) drop its app records (address match; nameless-address
    //    records only when no same-name source remains)
    BOOL sameNameRemains = NO;
    for (NSUInteger i = 0; i < MCount(gSources); i++) {
        id other = MAt(gSources, i);
        if (other == sd) continue;
        if (name && strEqId(dictGet(other, "name"), name)) sameNameRemains = YES;
    }
    markSourceRemoved(address, name, !sameNameRemains);
    if (gApps) {
        id apps = retain(newArray());
        id objs = retain(newArray());
        for (NSUInteger i = 0; i < MCount(gApps); i++) {
            id a = MAt(gApps, i);
            id recAddr = dictGet(a, "sourceAddress");
            BOOL drop = NO;
            if (address && nonEmptyStr(recAddr))
                drop = addressListContains(
                    ({ id one = newArray(); arrAdd(one, address); one; }), recAddr);
            else if (!sameNameRemains && name)
                drop = strEqId(dictGet(a, "source"), name);
            if (drop) continue;
            arrAdd(apps, a);
            arrAdd(objs, (gAppObjs && i < MCount(gAppObjs))
                ? MAt(gAppObjs, i) : M(CLS("NSNull"), "null"));
        }
        MV(gApps, "release"); gApps = apps;
        if (gAppObjs) MV(gAppObjs, "release");
        gAppObjs = objs;
    }
    // 3) drop the source card
    if (gSources) {
        id sources = retain(newArray());
        for (NSUInteger i = 0; i < MCount(gSources); i++) {
            id other = MAt(gSources, i);
            if (other == sd) continue;
            if (address && nonEmptyStr(dictGet(other, "address")) &&
                addressListContains(
                    ({ id one = newArray(); arrAdd(one, address); one; }),
                    dictGet(other, "address")))
                continue;
            arrAdd(sources, other);
        }
        MV(gSources, "release"); gSources = sources;
    }
    if (gSourceFilter && name && strEqId(gSourceFilter, name)) {
        MV(gSourceFilter, "release"); gSourceFilter = NULL;
    }
    if (gAppsLoadedSource && name && strEqId(gAppsLoadedSource, name)) {
        MV(gAppsLoadedSource, "release"); gAppsLoadedSource = NULL;
    }
    gMode = 0; gFilter = 0;
    if (MCount(gApps) > 0) recomputeCounts();
    else { gCachedUpdateCount = 0; gMatchedCount = 0; }
    savePrefs();
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gAnimateNextContent = YES;
    gDataVersion++;
    refresh();
    showToast(appendStr(nsstr("已删除源："), name ? name : nsstr("")));
    MV(gPendingDeleteSource, "release"); gPendingDeleteSource = NULL;
}
static void showAddSource(void) {
    gForcePanelAnim = YES;
    id panel = makePanel(300);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    // lift the panel so the keyboard does not cover the buttons
    CGRect pf = MRect(panel, "frame");
    if (pf.origin.y > 76) {
        pf.origin.y = 76;
        MVRect(panel, "setFrame:", pf);
    }
    makeLabel(panel, nsstr("添加源"),
              rectMake(16, 16, pb.size.width - 32, 26), 17, YES, labelColor());
    fullText(makeLabel(panel, nsstr("输入源链接（AltStore 格式 JSON）"),
              rectMake(16, 48, pb.size.width - 32, 24), 13, NO, secondaryColor()), 2);
    if (!gAddSourceField) {
        id cls = CLS("UITextField");
        gAddSourceField = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"), rectMake(16, 84, pb.size.width - 32, 46))) : NULL;
        if (gAddSourceField) {
            MVL(gAddSourceField, "setBorderStyle:", 3);
            if (responds(gAddSourceField, "setClearButtonMode:"))
                MVL(gAddSourceField, "setClearButtonMode:", 1);
            MVL(gAddSourceField, "setKeyboardType:", 3); // URL
            MVL(gAddSourceField, "setAutocapitalizationType:", 0);
            MVL(gAddSourceField, "setAutocorrectionType:", 1); // no
            MVL(gAddSourceField, "setReturnKeyType:", 1); // go
            if (responds(gAddSourceField, "setDelegate:"))
                MV1(gAddSourceField, "setDelegate:", gHelper);
        }
    }
    if (gAddSourceField) {
        MV(gAddSourceField, "removeFromSuperview");
        MVRect(gAddSourceField, "setFrame:", rectMake(16, 84, pb.size.width - 32, 46));
        MV1(gAddSourceField, "setBackgroundColor:",
            panelChipColor(isDarkMode(panel)));
        MV1(gAddSourceField, "setTextColor:", labelColor());
        MV1(gAddSourceField, "setTintColor:", labelColor());
        if (responds(gAddSourceField, "setPlaceholder:"))
            MV1(gAddSourceField, "setPlaceholder:", nsstr("https://…/source.json"));
        id f = fontOf(14, NO);
        if (f) MV1(gAddSourceField, "setFont:", f);
        id layer = M(gAddSourceField, "layer");
        if (layer) MVD(layer, "setCornerRadius:", 12);
        MVB(gAddSourceField, "setClipsToBounds:", YES);
        MV1(panel, "addSubview:", gAddSourceField);
        MV(gAddSourceField, "becomeFirstResponder");
    }
    CGFloat halfW = (pb.size.width - 32 - 8) / 2;
    addIconButton(panel, nsstr("粘贴"), "doc.on.clipboard",
                  rectMake(16, 146, halfW, 44), "addSourcePaste:", 0);
    id addBtn = addIconButton(panel, nsstr("添加"), "plus.circle",
                  rectMake(16 + halfW + 8, 146, halfW, 44), "addSourceConfirm:", 0);
    if (addBtn) {
        MV1(addBtn, "setBackgroundColor:", M(CLS("UIColor"), "systemBlueColor"));
        if (responds(addBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                addBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "whiteColor"), 0);
        MV1(addBtn, "setTintColor:", M(CLS("UIColor"), "whiteColor"));
    }
    enlargeCloseTitle(panelButton(panel, nsstr("取消"), 204, "panelClose:", 0));
}
static void addSourceDoneCallback(void *ctx);
static void addSourceWorkCallback(void *ctx) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id job = (id)ctx;
    id address = dictGet(job, "address");
    id data = address ? fetchURLData(address) : NULL;
    id obj = data ? jsonFromData(data) : NULL;
    BOOL ok = isKind(obj, "NSDictionary") && isKind(dictGet(obj, "apps"), "NSArray");
    if (ok) {
        writeSourceCache(address, data);
        id sourcesOut = retain(newArray());
        id appsOut = retain(newArray());
        id objsOut = retain(newArray());
        id installedMap = dictGet(job, "installedMap");
        if (!installedMap) installedMap = newDict();
        fillInstalledFromDisk(installedMap);
        parseCatalogDict(obj, NULL, address, sourcesOut, appsOut, objsOut,
                         installedMap);
        dictSet(job, "sources", sourcesOut);
        dictSet(job, "apps", appsOut);
        dictSet(job, "objs", objsOut);
        MV(sourcesOut, "release"); MV(appsOut, "release"); MV(objsOut, "release");
    }
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithBool:"))
        dictSet(job, "ok", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), ok));
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, job, addSourceDoneCallback);
}
static void addSourceDoneCallback(void *ctx) {
    id job = (id)ctx;
    id address = dictGet(job, "address");
    id okNum = dictGet(job, "ok");
    BOOL ok = okNum && responds(okNum, "boolValue") && MB(okNum, "boolValue");
    if (gAddingSourceAddresses && address)
        MV1(gAddingSourceAddresses, "removeObjectForKey:",
            canonicalAddressKey(address));
    // Deleted again while fetching: discard the result.
    if (!address || sourceAddressRemoved(address) ||
        !addressListContains(storedSourceAddresses(), address)) {
        MV(job, "release");
        return;
    }
    id parsedSources = dictGet(job, "sources");
    id parsed = MCount(parsedSources) > 0 ? MAt(parsedSources, 0) : NULL;
    if (ok && parsed) {
        // replace the placeholder card with the real source
        if (!gSources) gSources = retain(newArray());
        BOOL replaced = NO;
        for (NSUInteger i = 0; i < MCount(gSources); i++) {
            id old = MAt(gSources, i);
            if (!addressListContains(
                    ({ id one = newArray(); arrAdd(one, address); one; }),
                    dictGet(old, "address"))) continue;
            id ups = dictGet(old, "updates");
            if (ups) dictSet(parsed, "updates", ups);
            if (responds(gSources, "replaceObjectAtIndex:withObject:"))
                ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                    gSources, S("replaceObjectAtIndex:withObject:"), i, parsed);
            replaced = YES;
            break;
        }
        if (!replaced) arrAdd(gSources, parsed);
        mergeAppRecords(dictGet(job, "apps"), dictGet(job, "objs"));
        refreshInstalledFields(); // recomputes counts itself
        savePrefs();
        gAnimateNextContent = YES;
        gDataVersion++;
        refresh();
        showToast(appendStr(nsstr("已添加源："),
                    dictGet(parsed, "name") ? dictGet(parsed, "name") : nsstr("")));
    } else {
        // Mirrors the native page: the subscription stays, a manual
        // refresh can load it later.
        showToast(nsstr("已添加源，暂时无法读取，稍后手动刷新"));
        gDataVersion++;
        refresh();
    }
    MV(job, "release");
}
static void confirmAddSource(void) {
    id raw = gAddSourceField ? M(gAddSourceField, "text") : NULL;
    id address = normalizeSourceInput(raw);
    if (!address) {
        showToast(nsstr("源链接无效，请检查后重试"));
        return;
    }
    if (addressListContains(storedSourceAddresses(), address) ||
        addressListContains(effectiveSourceAddresses(), address)) {
        showToast(nsstr("这个源已经添加过了"));
        return;
    }
    clearSourceRemoved(address, NULL);
    // subscribe first (native behaviour), then load it
    id stored = storedSourceAddresses();
    arrAdd(stored, address);
    writeStoredSourceAddresses(stored);
    if (!gSources) gSources = retain(newArray());
    id sd = newDict();
    id urlCls = CLS("NSURL");
    id url = (urlCls && responds(urlCls, "URLWithString:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(urlCls, S("URLWithString:"), address) : NULL;
    id host = url ? M(url, "host") : NULL;
    dictSet(sd, "name", host && strLen(host) > 0 ? host : nsstr("新源"));
    dictSet(sd, "address", address);
    dictSet(sd, "icon", nsstr(""));
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithInteger:"))
        dictSet(sd, "count", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), 0));
    arrAdd(gSources, sd);
    if (gAddSourceField) {
        MV1(gAddSourceField, "setText:", nsstr(""));
        MV(gAddSourceField, "resignFirstResponder");
    }
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gMode = 0; gFilter = 0;
    if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
    savePrefs();
    gAnimateNextContent = YES;
    gDataVersion++;
    refresh();
    showToast(nsstr("正在添加源…"));
    if (!gAddingSourceAddresses) gAddingSourceAddresses = retain(newDict());
    id key = canonicalAddressKey(address);
    if (key && M1(gAddingSourceAddresses, "objectForKey:", key)) return;
    if (key && responds(gAddingSourceAddresses, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            gAddingSourceAddresses, S("setObject:forKey:"), nsstr("1"), key);
    id job = newDict();
    dictSet(job, "address", address);
    dictSet(job, "installedMap", installedMapFromStore(storeShared()));
    retain(job);
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, job, addSourceWorkCallback);
    else addSourceWorkCallback(job);
}
// Drag reorder (source list, one per row): long press to the
// threshold pops the delete choice immediately; dragging then
// dismisses it and moves the card, others shift, drop persists.
static CGFloat sourceDragRowY(NSInteger pos) { return 8 + pos * 104; }
static void sourceDragShiftApply(void *ctx) {
    (void)ctx;
    for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++) {
        if ((NSInteger)i == gDragSourcePos) continue;
        NSInteger disp = (NSInteger)i;
        if (gDragSourcePos < gDragTargetPos && disp > gDragSourcePos &&
            disp <= gDragTargetPos) disp--;
        else if (gDragSourcePos > gDragTargetPos && disp >= gDragTargetPos &&
                 disp < gDragSourcePos) disp++;
        id card = MAt(gSourceCardViews, i);
        CGRect f = MRect(card, "frame");
        f.origin.y = sourceDragRowY(disp);
        MVRect(card, "setFrame:", f);
    }
}
static void sourceDragShiftOthers(void) {
    // Native reorder spring (cards glide to their new rows).
    if (nativeSpring(0.28, 0, 0.90, 0.1, sourceDragShiftApply, NULL))
        return;
    id uiCls = CLS("UIView");
    if (uiCls && responds(uiCls, "beginAnimations:context:"))
        ((void (*)(id, SEL, id, void *))objc_msgSend)(
            uiCls, S("beginAnimations:context:"), NULL, NULL);
    if (uiCls && responds(uiCls, "setAnimationDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            uiCls, S("setAnimationDuration:"), 0.30);
    sourceDragShiftApply(NULL);
    if (uiCls && responds(uiCls, "commitAnimations")) MV(uiCls, "commitAnimations");
}
static void sourceDragUpdate(CGFloat contentY) {
    if (!gDragSourceCard) return;
    CGFloat centerY = gDragCardStartCenterY + (contentY - gDragStartContentY);
    NSInteger count = (NSInteger)MCount(gSourceCardViews);
    CGFloat minY = sourceDragRowY(0) + 46;
    CGFloat maxY = sourceDragRowY(count > 0 ? count - 1 : 0) + 46;
    if (centerY < minY) centerY = minY;
    if (centerY > maxY) centerY = maxY;
    CGRect f = MRect(gDragSourceCard, "frame");
    f.origin.y = centerY - 46;
    MVRect(gDragSourceCard, "setFrame:", f);
    if (contentY - gDragStartContentY > 8 ||
        gDragStartContentY - contentY > 8)
        gDragSourceMoved = YES;
    NSInteger target = (NSInteger)((centerY - 8) / 104);
    if (target < 0) target = 0;
    if (target > count - 1) target = count - 1;
    if (target != gDragTargetPos) {
        gDragTargetPos = target;
        gDragSourceMoved = YES;
        sourceDragShiftOthers();
    }
}
static void sourceDragStopAuto(void) {
    if (gDragAutoLink) {
        MV(gDragAutoLink, "invalidate");
        MV(gDragAutoLink, "release");
        gDragAutoLink = NULL;
    }
    gDragAutoLastTs = 0;
    gDragAutoScheduled = NO;
    if (gHelper) {
        id nsCls = CLS("NSObject");
        if (nsCls && responds(nsCls,
            "cancelPreviousPerformRequestsWithTarget:selector:object:"))
            ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(nsCls,
                S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
                gHelper, S("sourceDragAutoScroll:"), NULL);
    }
}
static void sourceDragScheduleAuto(void) {
    if (gDragAutoScheduled || !gHelper) return;
    // Per-frame display-link stepping (80-120Hz) instead of
    // 10pt jumps every 50ms; timer only as fallback.
    gDragAutoLink = makeAutoScrollLink(gHelper, "sourceDragAutoScroll:");
    if (gDragAutoLink) {
        gDragAutoScheduled = YES;
        gDragAutoLastTs = 0;
        return;
    }
    gDragAutoScheduled = YES;
    // Common modes: a default-mode timer can starve while the
    // finger is down dragging (runloop tracking).
    if (responds(gHelper, "performSelector:withObject:afterDelay:inModes:")) {
        id modes = newArray();
        if (modes) {
            arrAdd(modes, nsstr("kCFRunLoopCommonModes"));
            arrAdd(modes, nsstr("kCFRunLoopDefaultMode"));
            ((void (*)(id, SEL, SEL, id, double, id))objc_msgSend)(gHelper,
                S("performSelector:withObject:afterDelay:inModes:"),
                S("sourceDragAutoScroll:"), NULL, 0.016, modes);
        } else gDragAutoScheduled = NO;
    } else if (responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("sourceDragAutoScroll:"), NULL, 0.016);
    else gDragAutoScheduled = NO;
}
static void sourceDragCancelPendingRebuild(void) {
    id nsCls = CLS("NSObject");
    if (nsCls && gHelper &&
        responds(nsCls, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(nsCls,
            S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("sourceDragRebuild:"), NULL);
}
static void sourceDragAutoScrollStep(id link) {
    if (!gDragAutoLink) gDragAutoScheduled = NO;
    if (!gDragSourceCard || !gContentScroll || !gOverlay) {
        sourceDragStopAuto();
        return;
    }
    CGRect ob = MRect(gOverlay, "bounds");
    // ~220pt/s continuous, frame-rate independent.
    CGFloat step = 220 * autoScrollDelta(link, &gDragAutoLastTs);
    CGFloat dir = 0;
    if (gDragLastOverlayY < gContentTop + 56) dir = -step;
    else if (gDragLastOverlayY > ob.size.height - 150) dir = step;
    if (dir == 0) { sourceDragStopAuto(); return; }
    CGPoint off = ((CGPoint (*)(id, SEL))objc_msgSend)(
        gContentScroll, S("contentOffset"));
    CGFloat topInset = gContentTop + (gManualRefreshing ? 56 : 0);
    CGSize cs = ((CGSize (*)(id, SEL))objc_msgSend)(
        gContentScroll, S("contentSize"));
    CGFloat maxOff = cs.height - ob.size.height;
    off.y += dir;
    if (off.y < -topInset) off.y = -topInset;
    if (maxOff > -topInset && off.y > maxOff) off.y = maxOff;
    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
        gContentScroll, S("setContentOffset:"), off);
    sourceDragUpdate(gDragLastOverlayY + off.y);
    if (!gDragAutoLink) sourceDragScheduleAuto(); // timer fallback
}
static void sourceDragEnd(BOOL cancelled);

static void applySourceWiggle(void) {
    if (!gSourceCardViews) return;
    id animCls = CLS("CABasicAnimation");
    id numCls = CLS("NSNumber");
    for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++) {
        id c = MAt(gSourceCardViews, i);
        if (!c) continue;
        id layer = M(c, "layer");
        if (!layer) continue;
        if (!gSourceJiggle || gMode != 0) {
            if (responds(layer, "removeAnimationForKey:"))
                MV1(layer, "removeAnimationForKey:", nsstr("lcJiggle"));
            continue;
        }
        if (!animCls || !numCls) continue;
        id anim = responds(animCls, "animationWithKeyPath:")
            ? M1(animCls, "animationWithKeyPath:", nsstr("transform.rotation.z"))
            : NULL;
        if (!anim) continue;
        double amp = (i % 2) ? 0.017 : -0.017; // ~1deg, same as App page
        MV1(anim, "setFromValue:",
            ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), amp));
        MV1(anim, "setToValue:",
            ((id (*)(id, SEL, double))objc_msgSend)(numCls, S("numberWithDouble:"), -amp));
        MVD(anim, "setDuration:", 0.12 + (i % 3) * 0.012);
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
static void setSourceJiggle(BOOL on) {
    gSourceJiggle = on;
    // In jiggle the next touch drags at once (no re-long-press);
    // outside jiggle the anti-mistouch 0.9s applies.
    if (gSourceListGesture)
        MVD(gSourceListGesture, "setMinimumPressDuration:", on ? 0.05 : 0.9);
    applySourceWiggle();
    if (on && gOverlay && gHelper) {
        CGRect ob = MRect(gOverlay, "bounds");
        if (!gSourceJiggleDoneBtn) {
            id btn = makeButton(gOverlay, rectMake(0,0,92,36), "sourceJiggleDone:", 0);
            if (btn) {
                gSourceJiggleDoneBtn = retain(btn);
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    btn, S("setTitle:forState:"),
                    nsstr("\xe5\xae\x8c\xe6\x88\x90"), 0); // done
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    btn, S("setTitleColor:forState:"),
                    M(CLS("UIColor"), isDarkMode(gOverlay) ? "whiteColor" : "blackColor"), 0);
                MV1(btn, "setBackgroundColor:", panelChipColor(isDarkMode(gOverlay)));
                id layer = M(btn, "layer");
                if (layer) { MVD(layer, "setCornerRadius:", 18); MVB(layer, "setMasksToBounds:", YES); }
            }
        }
        if (gSourceJiggleDoneBtn) {
            MVRect(gSourceJiggleDoneBtn, "setFrame:",
                   rectMake((ob.size.width - 92) / 2, ob.size.height - 118, 92, 36));
            if (M(gSourceJiggleDoneBtn, "superview") != gOverlay)
                MV1(gOverlay, "addSubview:", gSourceJiggleDoneBtn);
            MV1(gOverlay, "bringSubviewToFront:", gSourceJiggleDoneBtn);
            MVB(gSourceJiggleDoneBtn, "setHidden:", NO);
        }
        if (!gSourceJiggleTap) {
            id tapCls = CLS("UITapGestureRecognizer");
            id tap = tapCls ? M(tapCls, "alloc") : NULL;
            if (tap && responds(tap, "initWithTarget:action:")) {
                tap = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                    tap, S("initWithTarget:action:"), gHelper, S("sourceJiggleTap:"));
                if (tap) {
                    MVB(tap, "setCancelsTouchesInView:", NO);
                    if (responds(tap, "setDelegate:")) MV1(tap, "setDelegate:", gHelper);
                    gSourceJiggleTap = retain(tap);
                    MV1(gOverlay, "addGestureRecognizer:", tap);
                    MV(tap, "release");
                }
            }
        }
    } else if (gSourceJiggleDoneBtn) {
        MVB(gSourceJiggleDoneBtn, "setHidden:", YES);
    }
}
static void helperSourceJiggleDone(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    setSourceJiggle(NO);
}
static void helperSourceExitJiggle(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Floating ball tapped: leave jiggle/reorder mode.
    if (gSourceJiggle && !gDragSourceCard) setSourceJiggle(NO);
}
static void helperSourceJiggleTap(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!gSourceJiggle || gDragSourceCard || gMode != 0 || !recognizer) return;
    if (gPanelView && !MB(gPanelView, "isHidden")) return;
    // Any blank exits, including header/search-row gaps: those
    // points converted into content coords could land inside a
    // card frame and wrongly keep jiggle, so judge chrome first.
    if (gOverlay && responds(recognizer, "locationInView:")) {
        CGPoint po = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
            recognizer, S("locationInView:"), gOverlay);
        if (gSourceJiggleDoneBtn && !MB(gSourceJiggleDoneBtn, "isHidden")) {
            CGRect f = MRect(gSourceJiggleDoneBtn, "frame");
            if (po.x >= f.origin.x && po.x <= f.origin.x + f.size.width &&
                po.y >= f.origin.y && po.y <= f.origin.y + f.size.height)
                return; // done button handles it
        }
        if (po.y < gContentTop) { setSourceJiggle(NO); return; }
    }
    CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), gContentScroll);
    if (gSourceCardViews) {
        for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++) {
            id c = MAt(gSourceCardViews, i);
            if (!c) continue;
            CGRect f = MRect(c, "frame");
            if (pt.x >= f.origin.x && pt.x <= f.origin.x + f.size.width &&
                pt.y >= f.origin.y && pt.y <= f.origin.y + f.size.height)
                return; // tap on card: stay jiggling
        }
    }
    setSourceJiggle(NO); // tap blank: exit, like iOS home screen
}
static BOOL sourceDragBegin(NSInteger idx, id card, id recognizer) {
    sourceDragCancelPendingRebuild();
    if (gDragSourceCard) sourceDragEnd(YES); // stale state: reset first
    if (idx < 0 || idx >= (NSInteger)MCount(gSources) || !card) return NO;
    NSInteger pos = -1;
    for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++)
        if (MAt(gSourceCardViews, i) == card) { pos = (NSInteger)i; break; }
    if (pos < 0) return NO;
    gDragSourcePos = pos; gDragTargetPos = pos; gDragSourceIdx = idx;
    gDragSourceMoved = NO;
    gDragSourceCard = retain(card);
    CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), gContentScroll);
    gDragStartContentY = pt.y;
    CGRect f = MRect(card, "frame");
    gDragCardStartCenterY = f.origin.y + f.size.height / 2;
    CGPoint opt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), gOverlay);
    gDragLastOverlayY = opt.y;
    MV1(gContentScroll, "bringSubviewToFront:", card);
    MVB(gContentScroll, "setScrollEnabled:", NO);
    if (gSourceReorderMode) {
        LCScaleCtx ctx; ctx.view = card; ctx.scale = 1.03;
        ctx.alpha = 0.96; ctx.useAlpha = YES;
        if (!nativeSpring(0.24, 0, 0.82, 0.2, scaleInvoke, &ctx)) {
            AffineTransform_ tr = {1.03, 0, 0, 1.03, 0, 0};
            if (responds(card, "setTransform:"))
                ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                    card, S("setTransform:"), tr);
            MVD(card, "setAlpha:", 0.96);
        }
    } else {
        animatePress(card, NO); // clear press-in scale under the menu
    }
    // Delete choice pops the moment the long press reaches its
    // duration (Began), not on release. If the finger then drags,
    // sourceDragChanged dismisses it and reorder takes over.
    gSourceDeleteMenuShown = NO;
    BOOL wasJiggle = gSourceJiggle;
    if (gSourceReorderMode && !gSourceJiggle) setSourceJiggle(YES);
    if (!wasJiggle && gSourceDeleteMode) {
        showDeleteSourceConfirm(idx);
        gSourceDeleteMenuShown = gPanelView && !MB(gPanelView, "isHidden");
        // Full-screen delete panel must not intercept/cancel the
        // in-flight drag touch; re-enabled at dragEnd if the menu
        // stays open for the tap choice.
        if (gPanelView) MVB(gPanelView, "setUserInteractionEnabled:", NO);
    }
    return YES;
}
static void sourceDragChanged(id recognizer) {
    if (!gDragSourceCard) return;
    CGPoint opt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), gOverlay);
    gDragLastOverlayY = opt.y;
    BOOL searching = gQuery && responds(gQuery, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) > 0;
    if (searching) return; // reorder only in the full list
    CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("locationInView:"), gContentScroll);
    if (!gSourceReorderMode) {
        // Delete-only: dragging away cancels the delete, card stays.
        if (pt.y - gDragStartContentY > 8 ||
            gDragStartContentY - pt.y > 8) {
            gDragSourceMoved = YES;
            if (gSourceDeleteMenuShown && gPanelView)
                MVB(gPanelView, "setHidden:", YES);
            gSourceDeleteMenuShown = NO;
        }
        return;
    }
    // Both switches on: menu already popped at the threshold;
    // dragging dismisses it and reorder takes over seamlessly.
    if (gSourceDeleteMenuShown &&
        (pt.y - gDragStartContentY > 12 ||
         gDragStartContentY - pt.y > 12)) {
        if (gPanelView) MVB(gPanelView, "setHidden:", YES);
        gSourceDeleteMenuShown = NO;
    }
    sourceDragUpdate(pt.y);
    sourceDragScheduleAuto();
}
static void sourceDragEnd(BOOL cancelled) {
    if (!gDragSourceCard) return;
    id card = gDragSourceCard;
    NSInteger idx = gDragSourceIdx;
    NSInteger from = gDragSourcePos, to = gDragTargetPos;
    BOOL moved = gDragSourceMoved;
    gDragSourceCard = NULL;
    gDragSourcePos = gDragTargetPos = gDragSourceIdx = -1;
    gDragSourceMoved = NO;
    // Cancel any pending auto-scroll and fully restore scrolling:
    // leftover state here made the second reorder unresponsive.
    sourceDragStopAuto();
    if (gContentScroll) {
        MVB(gContentScroll, "setScrollEnabled:", YES);
        id pan = M(gContentScroll, "panGestureRecognizer");
        if (pan) MVB(pan, "setEnabled:", YES);
    }
    { LCScaleCtx ctx; ctx.view = card; ctx.scale = 1.0;
      ctx.alpha = 1; ctx.useAlpha = YES;
      if (!nativeSpring(0.28, 0, 0.86, 0.2, scaleInvoke, &ctx)) {
          AffineTransform_ tr = {1, 0, 0, 1, 0, 0};
          if (responds(card, "setTransform:"))
              ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                  card, S("setTransform:"), tr);
          MVD(card, "setAlpha:", 1);
      } }
    MV(card, "release");
    gSuppressCardTapUntil = nowSeconds() + 0.5; // release must not tap through
    (void)idx;
    if (cancelled && gSourceDeleteMenuShown && gPanelView)
        MVB(gPanelView, "setHidden:", YES);
    if (!cancelled && moved && gSourceReorderMode &&
        from != to && from >= 0 && to >= 0 &&
        from < (NSInteger)MCount(gSources) &&
        to < (NSInteger)MCount(gSources) &&
        from < (NSInteger)MCount(gSourceCardViews) &&
        to < (NSInteger)MCount(gSourceCardViews)) {
        id sources = retain(newArray());
        for (NSUInteger i = 0; i < MCount(gSources); i++)
            arrAdd(sources, MAt(gSources, i));
        id movedSource = MAt(sources, (NSUInteger)from);
        if (responds(sources, "removeObjectAtIndex:"))
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                sources, S("removeObjectAtIndex:"), (NSUInteger)from);
        if (responds(sources, "insertObject:atIndex:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                sources, S("insertObject:atIndex:"), movedSource, (NSUInteger)to);
        MV(gSources, "release"); gSources = sources;
        // Move the card view in lockstep and reposition in place.
        // No full rebuild and no delayed finish: the old delayed
        // rebuild could be skipped (or land mid-gesture) when the
        // next long press started, leaving stale cards/tags/scroll
        // state so only the first reorder worked. Same cards and
        // recognizers stay live, tags follow the new order, and
        // the second/third reorder starts from a clean state.
        id movedCard = MAt(gSourceCardViews, (NSUInteger)from);
        if (responds(gSourceCardViews, "removeObjectAtIndex:"))
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                gSourceCardViews, S("removeObjectAtIndex:"), (NSUInteger)from);
        if (responds(gSourceCardViews, "insertObject:atIndex:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                gSourceCardViews, S("insertObject:atIndex:"),
                movedCard, (NSUInteger)to);
        if (gVisible && from < (NSInteger)MCount(gVisible) &&
            to < (NSInteger)MCount(gVisible)) {
            id movedVis = MAt(gVisible, (NSUInteger)from);
            if (responds(gVisible, "removeObjectAtIndex:"))
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                    gVisible, S("removeObjectAtIndex:"), (NSUInteger)from);
            if (responds(gVisible, "insertObject:atIndex:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    gVisible, S("insertObject:atIndex:"),
                    movedVis, (NSUInteger)to);
        }
        persistSourceOrder();
        savePrefs();
    }
    // Settle every card at its row (also restores on cancel /
    // no-move) and retag to the current order. When the delete
    // menu popped at the threshold and the finger held still, it
    // simply stays open for the tap choice after release.
    BOOL fullList = MCount(gSourceCardViews) == MCount(gSources);
    for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++) {
        id c = MAt(gSourceCardViews, i);
        if (!c) continue;
        // Retag only in the full list: in search results the card
        // tag is the real source index, not the visible position.
        if (fullList) MVL(c, "setTag:", (NSInteger)i);
        CGRect f = MRect(c, "frame");
        f.origin.y = sourceDragRowY((NSInteger)i);
        MVRect(c, "setFrame:", f);
        AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
        if (responds(c, "setTransform:"))
            ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                c, S("setTransform:"), idtr);
        MVD(c, "setAlpha:", 1);
        MVB(c, "setUserInteractionEnabled:", YES);
        MVB(c, "setEnabled:", YES);
        if (responds(c, "setHighlighted:")) MVB(c, "setHighlighted:", NO);
        id grs = responds(c, "gestureRecognizers")
            ? M(c, "gestureRecognizers") : NULL;
        for (NSUInteger gi = 0; gi < MCount(grs); gi++)
            MVB(MAt(grs, gi), "setEnabled:", YES);
    }
    gSourceDeleteMenuShown = NO;
    if (gPanelView) MVB(gPanelView, "setUserInteractionEnabled:", YES);
    // No rebuild after reorder: cards/recognizers stay as-is with
    // retagged order. The old delayed rebuild replaced every card
    // 0.08s after drop; combined with per-card recognizers that
    // left the next long press unreliable (only one/two reorders
    // worked). The overlay-level gesture below survives rebuilds
    // and reorders alike.

}
static void showSettings(void) {
    loadPrefsOnce();
    loadLayoutOnce();
    // Diagnostics must show real current/latest: re-match against a
    // fresh disk-first installed scan before building the panel.
    if (MCount(gApps) > 0) refreshInstalledFields();
    id panel = makePanel(452);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    CGFloat pw = pb.size.width;
    id tLbl = makeLabel(panel, nsstr("\xe6\xba\x90\xe9\xa1\xb5\xe9\x9d\xa2\xe8\xae\xbe\xe7\xbd\xae"), // 源页面设置
                        rectMake(16, 14, pw - 32, 24), 16, YES, labelColor());
    if (responds(tLbl, "setTextAlignment:")) MVL(tLbl, "setTextAlignment:", 1);
    addSwitchRow(panel, "square.grid.2x2",
                 nsstr("\xe7\xbd\x91\xe6\xa0\xbc\xe6\xa8\xa1\xe5\xbc\x8f"), // 网格模式
                 52, gEnabled, "gridSwitchChanged:");
    addSwitchRow(panel, "trash",
                 nsstr("长按删除源"),
                 96, gSourceDeleteMode, "sourceDeleteSwitchChanged:");
    addSwitchRow(panel, "arrow.up.and.down.and.arrow.left.and.right",
                 nsstr("长按拖动排序"),
                 140, gSourceReorderMode, "sourceReorderSwitchChanged:");
    // Layout: switches, display scheme, restore ignores,
    // diagnostics, then 添加源 directly above 关闭. Every row
    // shares the same 16pt left/right margins; full-width buttons
    // are 44pt with 12pt gaps.
    {
    addRowIcon(panel, "rectangle.grid.2x2", 188);
    makeLabel(panel, nsstr("\xe6\x98\xbe\xe7\xa4\xba\xe6\x96\xb9\xe6\xa1\x88"), // 显示方案
              rectMake(48, 188, 76, 32), 15, NO, labelColor());
    {
        const char *titles[2] = {
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\x80\xe4\xb8\xaa", // 一行一个
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\xa4\xe4\xb8\xaa"}; // 一行两个
        CGFloat segW = (pw - 16 - 132 - 8) / 2;
        for (NSInteger i = 0; i < 2; i++) {
            NSInteger cols = i + 1;
            id seg = makeButton(panel,
                rectMake(132 + i * (segW + 8), 186, segW, 36), "colsTapped:", cols);
            if (!seg) continue;
            BOOL sel = (gCols == cols);
            MV1(seg, "setBackgroundColor:", sel
                ? M(CLS("UIColor"), "systemBlueColor")
                : panelChipColor(isDarkMode(panel)));
            if (responds(seg, "setTitle:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    seg, S("setTitle:forState:"), nsstr(titles[i]), 0);
            if (responds(seg, "setTitleColor:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    seg, S("setTitleColor:forState:"),
                    sel ? M(CLS("UIColor"), "whiteColor") : labelColor(), 0);
            id lbl = M(seg, "titleLabel");
            id f = fontOf(13, NO);
            if (lbl && f) MV1(lbl, "setFont:", f);
            fullButtonTitle(seg);
            id layer = M(seg, "layer");
            if (layer) MVD(layer, "setCornerRadius:", 10);
            MVB(seg, "setClipsToBounds:", YES);
        }
    }
    }
    NSInteger igCount = (NSInteger)MCount(gIgnored);
    NSInteger igForeverCount = (NSInteger)MCount(gIgnoredForever);
    id numCls = CLS("NSNumber");
    id igStr = numCls ? M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
        numCls, S("numberWithInteger:"), igCount), "description") : nsstr("0");
    id igFStr = numCls ? M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
        numCls, S("numberWithInteger:"), igForeverCount), "description") : nsstr("0");
    // Restore this-version ignores and permanent ignores separately,
    // side by side on one row.
    {
    CGFloat igW = (pw - 32 - 8) / 2;
    id igTitle = nsstr("\xe6\x81\xa2\xe5\xa4\x8d\xe6\x9c\xac\xe6\xac\xa1\xe5\xbf\xbd\xe7\x95\xa5\xef\xbc\x88");
    igTitle = M1(igTitle, "stringByAppendingString:", igStr);
    igTitle = M1(igTitle, "stringByAppendingString:", nsstr("\xef\xbc\x89"));
    addIconButton(panel, igTitle, "arrow.uturn.backward",
                  rectMake(16, 236, igW, 44), "clearIgnored:", 1);
    id igFTitle = nsstr("\xe6\x81\xa2\xe5\xa4\x8d\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5\xef\xbc\x88");
    igFTitle = M1(igFTitle, "stringByAppendingString:", igFStr);
    igFTitle = M1(igFTitle, "stringByAppendingString:", nsstr("\xef\xbc\x89"));
    addIconButton(panel, igFTitle, "arrow.uturn.backward",
                  rectMake(16 + igW + 8, 236, igW, 44), "clearIgnored:", 2);
    }
    {   // diagnostics: read result + match result only
        id diag = nsstr("\xe8\xaf\xbb\xe5\x8f\x96\xef\xbc\x9a\xe6\xba\x90 ");
        diag = M1(diag, "stringByAppendingString:", intString((NSInteger)MCount(gSources)));
        diag = M1(diag, "stringByAppendingString:",
                  nsstr(" \xc2\xb7 \xe5\xba\x94\xe7\x94\xa8 "));
        diag = M1(diag, "stringByAppendingString:", intString((NSInteger)MCount(gApps)));
        diag = M1(diag, "stringByAppendingString:",
                  nsstr(" \xc2\xb7 \xe5\xb7\xb2\xe5\xae\x89\xe8\xa3\x85 "));
        diag = M1(diag, "stringByAppendingString:",
                  intString(gInstalledCount < 0 ? 0 : gInstalledCount));
        diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
        diag = M1(diag, "stringByAppendingString:",
                  nsstr("\xe5\x8c\xb9\xe9\x85\x8d "));
        diag = M1(diag, "stringByAppendingString:",
                  intString(gMatchedCount < 0 ? 0 : gMatchedCount));
        diag = M1(diag, "stringByAppendingString:",
                  nsstr(" \xc2\xb7 \xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0 "));
        diag = M1(diag, "stringByAppendingString:",
                  intString(gCachedUpdateCount < 0 ? 0 : gCachedUpdateCount));
        // Only the read + match result lines are shown (two lines);
        // panel height is tightened accordingly above.
        CGFloat diagH = 36;
        id dl = makeLabel(panel, diag, rectMake(16, 292, pw - 32, diagH),
                          12, NO, secondaryColor());
        fullText(dl, 0);
    }
    addIconButton(panel, nsstr("添加源"), "plus.circle",
                  rectMake(16, pb.size.height - 112, pw - 32, 44),
                  "addSourceTapped:", 0);
    {
        // Close: no xmark icon, enlarged 20pt bold title
        // (same as the App-page settings close button).
        id closeBtn = addIconButton(panel, nsstr("\xe5\x85\xb3\xe9\x97\xad"), NULL,
                      rectMake(16, pb.size.height - 56, pw - 32, 44),
                      "panelClose:", 0);
        id clbl = closeBtn ? M(closeBtn, "titleLabel") : NULL;
        id cf = fontOf(20, YES);
        if (clbl && cf) MV1(clbl, "setFont:", cf);
    }
}

// ---- native top button row alignment ----
// The gear must sit exactly on the original top button row (same y
// and height as the native refresh/+ circles), in both grid and
// native mode. A hard-coded safeTop+4 was a few points off, so
// measure the native buttons themselves: scan the host hierarchy
// (skipping our overlay/panel/float button) for button-like views
// in the top strip and take their frame in host coordinates.
static CGFloat gTopRowY = -1, gTopRowH = 44, gTopRowRightX = -1;
static CGFloat gTopRowCacheW = 0, gTopRowCacheH = 0;
static void scanTopButtons(id view, id host, int depth, CGFloat safeTop,
                           CGFloat hostW, CGFloat *bestScore,
                           CGFloat *bestY, CGFloat *bestH,
                           CGFloat *rightX) {
    if (!view || depth > 14) return;
    if (view == gOverlay || view == gPanelView || view == gFloatBtn) return;
    if (MB(view, "isHidden")) return;
    if (view != host &&
        (isKind(view, "UIButton") || classNameContains(view, "BarButton") ||
         classNameContains(view, "ToolbarButton"))) {
        CGRect f = MRect(view, "bounds");
        if (responds(view, "convertRect:toView:"))
            f = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
                view, S("convertRect:toView:"), f, host);
        CGFloat cy = f.origin.y + f.size.height / 2;
        if (f.size.height >= 28 && f.size.height <= 64 &&
            f.size.width >= 28 && f.size.width <= 84 &&
            f.origin.y >= safeTop - 24 && f.origin.y < safeTop + 90 &&
            cy > safeTop - 10) {
            CGFloat score = cy - (safeTop + 22);
            if (score < 0) score = -score;
            if (score < *bestScore) {
                *bestScore = score;
                *bestY = f.origin.y;
                *bestH = f.size.height;
            }
            if (f.origin.x > hostW * 0.5 &&
                (*bestY < 0 || (cy - (*bestY + *bestH / 2) < 8 &&
                                 (*bestY + *bestH / 2) - cy < 8)) &&
                (*rightX < 0 || f.origin.x < *rightX))
                *rightX = f.origin.x;
        }
    }
    id subs = M(view, "subviews");
    for (NSUInteger i = 0; i < MCount(subs); i++)
        scanTopButtons(MAt(subs, i), host, depth + 1, safeTop, hostW,
                       bestScore, bestY, bestH, rightX);
}
// Returns gear y/height aligned to the native row; rightX (when
// found) is the left edge of the leftmost native right-side button.
static void nativeTopRow(id host, CGFloat *yOut, CGFloat *hOut,
                         CGFloat *rightXOut) {
    CGRect b = MRect(host, "bounds");
    CGFloat safeTop = safeTopOf(host);
    if (gTopRowY >= 0 && gTopRowCacheW == b.size.width &&
        gTopRowCacheH == b.size.height) {
        *yOut = gTopRowY; *hOut = gTopRowH;
        if (rightXOut) *rightXOut = gTopRowRightX;
        return;
    }
    CGFloat bestScore = 1e9, bestY = -1, bestH = 44, rightX = -1;
    scanTopButtons(host, host, 0, safeTop, b.size.width,
                   &bestScore, &bestY, &bestH, &rightX);
    if (bestY >= 0) {
        CGFloat h = bestH;
        if (h < 40) h = 40;
        if (h > 48) h = 48;
        gTopRowY = bestY + (bestH - h) / 2;
        gTopRowH = h;
        gTopRowRightX = rightX;
        gTopRowCacheW = b.size.width;
        gTopRowCacheH = b.size.height;
    } else {
        // No native button measurable yet: align to the safe-area
        // top itself (native row starts there), don't cache.
        gTopRowY = -1;
        *yOut = safeTop;
        *hOut = 44;
        if (rightXOut) *rightXOut = -1;
        return;
    }
    *yOut = gTopRowY; *hOut = gTopRowH;
    if (rightXOut) *rightXOut = gTopRowRightX;
}

static NSInteger dlActiveCount(void);
static void dlReshowProgress(void);
// ---- refresh / overlay ----
// Re-assert panel geometry/interaction after rotation, tab or
// background returns: the dim frame, outside-tap button and panel
// position were only set in makePanel, so rotating with a panel
// open left a stale grey dim and an off-screen panel. Also undo
// any alpha/transform/interaction residue (interrupted entrance
// or press animation, drag delete-menu interaction gate) when no
// drag is in flight.
static void syncPanelFrame(id view) {
    if (!gPanelView || MB(gPanelView, "isHidden") || !view) return;
    CGRect b = MRect(view, "bounds");
    if (b.size.width <= 0 || b.size.height <= 0) return;
    MVRect(gPanelView, "setFrame:", b);
    MVD(gPanelView, "setAlpha:", 1);
    if (!gDragSourceCard)
        MVB(gPanelView, "setUserInteractionEnabled:", YES);
    id subs = M(gPanelView, "subviews");
    NSUInteger n = MCount(subs);
    if (n > 0) { // full-screen outside-tap dim button
        id dim = MAt(subs, 0);
        MVRect(dim, "setFrame:", b);
        MVD(dim, "setAlpha:", 1);
        MVB(dim, "setUserInteractionEnabled:", YES);
        AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
        if (responds(dim, "setTransform:"))
            ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                dim, S("setTransform:"), idtr);
    }
    if (n > 1) { // panel itself (last subview)
        id panel = MAt(subs, n - 1);
        CGRect pf = MRect(panel, "frame");
        if (pf.size.width > 0 && pf.size.height > 0) {
            pf.origin.x = (b.size.width - pf.size.width) / 2;
            if (pf.size.height >= b.size.height - 16)
                pf.origin.y = (b.size.height - pf.size.height) / 2;
            else {
                if (pf.origin.y < 8) pf.origin.y = 8;
                if (pf.origin.y > b.size.height - pf.size.height - 8)
                    pf.origin.y = b.size.height - pf.size.height - 8;
            }
            MVRect(panel, "setFrame:", pf);
        }
        MVD(panel, "setAlpha:", 1);
        MVB(panel, "setUserInteractionEnabled:", YES);
    }
}
// Cheap residue sweep for the signature-skip / native paths,
// which otherwise never re-assert overlay/scroll/float state: a
// single missed press-up, drag-end or external alpha/interaction
// change used to stick until a full rebuild happened to run.
static void syncOverlayState(id view) {
    if (gOverlay && !MB(gOverlay, "isHidden")) {
        MVD(gOverlay, "setAlpha:", 1);
        MVB(gOverlay, "setUserInteractionEnabled:", YES);
        AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
        if (responds(gOverlay, "setTransform:"))
            ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                gOverlay, S("setTransform:"), idtr);
    }
    if (gContentScroll && !gDragSourceCard) {
        MVB(gContentScroll, "setUserInteractionEnabled:", YES);
        MVB(gContentScroll, "setScrollEnabled:", YES);
        id pan = M(gContentScroll, "panGestureRecognizer");
        if (pan) MVB(pan, "setEnabled:", YES);
    }
    if (gFloatBtn && !MB(gFloatBtn, "isHidden")) {
        MVD(gFloatBtn, "setAlpha:", 1);
        MVB(gFloatBtn, "setUserInteractionEnabled:", YES);
        MVB(gFloatBtn, "setEnabled:", YES);
        AffineTransform_ idtr = {1, 0, 0, 1, 0, 0};
        if (responds(gFloatBtn, "setTransform:"))
            ((void (*)(id, SEL, AffineTransform_))objc_msgSend)(
                gFloatBtn, S("setTransform:"), idtr);
    }
    syncPanelFrame(view);
}
static void hideOverlay(void) {
    // Leaving the source page: cancel any in-flight drag (its
    // Ended/Cancelled may never arrive once hidden, leaving
    // scroll disabled, card scaled and panel interaction off),
    // restore the anchored App view synchronously instead of
    // waiting for the 0.5s watch poll (App tab showed alpha
    // 0.01 / interaction off = grey, clicks dead), and drop
    // keyboards whose fields are about to be hidden.
    if (gDragSourceCard) sourceDragEnd(YES);
    // Jiggle must not survive leaving the page: stale gSourceJiggle
    // kept the done button floating, intercepted source taps and
    // shortened app-card long-press to 0.05s on the next visit.
    if (gSourceJiggle) setSourceJiggle(NO);
    hostAnchorRestore(YES);
    if (gSearchField) MV(gSearchField, "resignFirstResponder");
    if (gAddSourceField) MV(gAddSourceField, "resignFirstResponder");
    if (gOverlay) MVB(gOverlay, "setHidden:", YES);
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
}
static void showFloatBtn(id view) {
    if (!view) return;
    CGRect b = MRect(view, "bounds");
    if (!gFloatBtn) {
        gFloatBtn = retain(makeButton(NULL, rectMake(0, 0, 44, 44),
                                      "settingsTapped:", 0));
        if (gFloatBtn) {
            id sym = symbolImage("gearshape");
            if (sym && responds(gFloatBtn, "setImage:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    gFloatBtn, S("setImage:forState:"), sym, 0);
            else stylePill(gFloatBtn, nsstr("\xe8\xae\xbe\xe7\xbd\xae"), NO); // 设置
            MV1(gFloatBtn, "setBackgroundColor:", chromeBg(NO, isDarkMode(view)));
            MV1(gFloatBtn, "setTintColor:", labelColor());
            id layer = M(gFloatBtn, "layer");
            if (layer) {
                MVD(layer, "setCornerRadius:", 22);
                MVD(layer, "setBorderWidth:", 1);
                id cg = M(chromeBorder(NO, isDarkMode(view)), "CGColor");
                if (cg && responds(layer, "setBorderColor:"))
                    ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
            }
            MVB(gFloatBtn, "setClipsToBounds:", YES);
        }
    }
    if (!gFloatBtn) return;
    if (M(gFloatBtn, "superview") != view) {
        MV(gFloatBtn, "removeFromSuperview");
        MV1(view, "addSubview:", gFloatBtn);
    }
    // Native page: gear exactly on the native top button row
    // (measured y/height), immediately left of the native + circle.
    CGFloat rowY = 0, rowH = 44;
    nativeTopRow(view, &rowY, &rowH, NULL);
    MVRect(gFloatBtn, "setFrame:",
           rectMake(b.size.width - 16 - rowH - 8 - rowH, rowY, rowH, rowH));
    id fl = M(gFloatBtn, "layer");
    if (fl) MVD(fl, "setCornerRadius:", rowH / 2);
    MVB(gFloatBtn, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gFloatBtn);
}
static void refreshInner(void) {
    if (gRefreshing) { gRefreshPending = YES; return; }
    loadPrefsOnce();
    loadLayoutOnce();
    if (guestForeground()) {
        // Guest took over mid-drag: the gesture will not deliver
        // Ended/Cancelled to the hidden overlay.
        if (gDragSourceCard) sourceDragEnd(YES);
        return;
    }
    // Downloads keep running on other tabs (background session);
    // keep the progress toast visible wherever the user goes.
    if (dlActiveCount() > 0) dlReshowProgress();
    NSInteger state = pageState();
    id view = hostView();
    if (view) restoreHostChain(view); // all host pages, see above
    if (state != 1 || !view) {
        hideOverlay();
        if (gFloatBtn) MVB(gFloatBtn, "setHidden:", YES);
        return;
    }
    if (!gEnabled || gNativeMode) {
        if (gOverlay) MVB(gOverlay, "setHidden:", YES); // keep settings panel if open
        showFloatBtn(view);
        syncOverlayState(view);
        if (gPanelView && !MB(gPanelView, "isHidden"))
            MV1(view, "bringSubviewToFront:", gPanelView);
        return;
    }
    if (gFloatBtn) MVB(gFloatBtn, "setHidden:", YES);
    loadCachedData(); // entry: cache only, no auto load/fetch
    CGRect bounds = MRect(view, "bounds");
    if (bounds.size.width <= 0) return;
    // Still stale after restore (layout reverted it): attach to
    // the nearest full-size ancestor, else build at window size
    // so the overlay covers the portrait screen.
    {
        id win = M(view, "window");
        CGSize eff = effectiveHostSize(view);
        CGRect wb = rectMake(0, 0, eff.width, eff.height);
        if (win && wb.size.width > 0 &&
            (bounds.size.width != wb.size.width ||
             bounds.size.height != wb.size.height)) {
            for (id v = M(view, "superview"); v && v != win;
                 v = M(v, "superview")) {
                CGRect vb = MRect(v, "bounds");
                if (vb.size.width == wb.size.width &&
                    vb.size.height == wb.size.height) {
                    view = v; bounds = vb; break;
                }
            }
            if (bounds.size.width != wb.size.width ||
                bounds.size.height != wb.size.height)
                bounds = rectMake(0, 0, wb.size.width, wb.size.height);
        }
    }
    // Skip full rebuild when nothing visible changed (hooks fire often).
    if (gOverlay && M(gOverlay, "superview") == view &&
        !MB(gOverlay, "isHidden") && gLastHostView == view &&
        gBuiltW == bounds.size.width && gBuiltH == bounds.size.height &&
        gBuiltMode == gMode && gBuiltFilter == gFilter &&
        gBuiltDataVersion == gDataVersion && gBuiltCols == gCols &&
        gBuiltManual == gManualRefreshing &&
        gBuiltWall == gWallOn && gBuiltDark == isDarkMode(view) &&
        ((gBuiltQuery == gQuery) || (gBuiltQuery && gQuery &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(gBuiltQuery, S("isEqualToString:"), gQuery))) &&
        ((gBuiltSourceFilter == gSourceFilter) || (gBuiltSourceFilter && gSourceFilter &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(gBuiltSourceFilter, S("isEqualToString:"), gSourceFilter)))) {
        syncOverlayState(view);
        MV1(view, "bringSubviewToFront:", gOverlay);
        if (gPanelView && !MB(gPanelView, "isHidden"))
            MV1(view, "bringSubviewToFront:", gPanelView);
        return;
    }
    gRefreshing = YES;
    CGFloat safeTop = safeTopOf(view);
    BOOL dark = isDarkMode(view);
    if (!gOverlay) {
        id cls = CLS("UIView");
        gOverlay = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"), bounds)) : NULL;
        if (gOverlay) MVL(gOverlay, "setAutoresizingMask:", 18);
    }
    if (!gOverlay) { gRefreshing = NO; return; }
    if (M(gOverlay, "superview") != view) {
        MV(gOverlay, "removeFromSuperview");
        MV1(view, "addSubview:", gOverlay);
    }
    MVRect(gOverlay, "setFrame:", bounds);
    MVB(gOverlay, "setHidden:", NO);
    // wallpaper + shade
    id wall = cachedWallpaper();
    if (wall) {
        if (!gWallView) {
            id cls = CLS("UIImageView");
            gWallView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                M(cls, "alloc"), S("initWithFrame:"), bounds)) : NULL;
        }
        if (gWallView) {
            MV1(gWallView, "setImage:", wall);
            MVL(gWallView, "setContentMode:", 2); // aspect fill, centered
            MVL(gWallView, "setAutoresizingMask:", 18);
            MVB(gWallView, "setClipsToBounds:", YES);
            MVB(gWallView, "setOpaque:", NO);
            MVB(gWallView, "setUserInteractionEnabled:", NO);
            if (M(gWallView, "superview") != gOverlay)
                MV1(gOverlay, "addSubview:", gWallView);
            MVRect(gWallView, "setFrame:", bounds);
            MVB(gWallView, "setHidden:", NO);
        }
        if (!gShadeView) {
            id cls = CLS("UIView");
            gShadeView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                M(cls, "alloc"), S("initWithFrame:"), bounds)) : NULL;
        }
        if (gShadeView) {
            MV1(gShadeView, "setBackgroundColor:", colorRGBA(0, 0, 0, dark ? 0.28 : 0.12));
            MVB(gShadeView, "setOpaque:", NO);
            MVB(gShadeView, "setUserInteractionEnabled:", NO);
            if (M(gShadeView, "superview") != gOverlay)
                MV1(gOverlay, "addSubview:", gShadeView);
            MVRect(gShadeView, "setFrame:", bounds);
            MVB(gShadeView, "setHidden:", NO);
        }
        MV1(gOverlay, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
        MVB(gOverlay, "setOpaque:", NO);
    } else {
        if (gWallView) MVB(gWallView, "setHidden:", YES);
        if (gShadeView) MVB(gShadeView, "setHidden:", YES);
        // Wallpaper off: auto by mode, opaque so native page
        // never shows through. Dark translucent-black tone,
        // light pale off-white.
        MV1(gOverlay, "setBackgroundColor:", dark
            ? colorRGBA(0.04, 0.04, 0.05, 1.0)
            : colorRGBA(0.93, 0.94, 0.96, 1.0));
        MVB(gOverlay, "setOpaque:", YES);
    }
    // header (rebuilt each refresh: simple). Button row y/height
    // measured from the native top buttons so refresh/title/gear
    // sit exactly on the original row, same as native mode.
    CGFloat rowY = safeTop, rowH = 44;
    nativeTopRow(view, &rowY, &rowH, NULL);
    if (gHeaderView) { MV(gHeaderView, "removeFromSuperview"); MV(gHeaderView, "release"); gHeaderView = NULL; }
    {
        id cls = CLS("UIView");
        gHeaderView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"),
            rectMake(0, rowY - 4, bounds.size.width, rowH + 8))) : NULL;
    }
    if (gHeaderView) {
        MV1(gOverlay, "addSubview:", gHeaderView);
        // left circular button: back in apps mode, manual refresh in
        // sources mode (add-source lives in the settings panel)
        id leftBtn = makeButton(gHeaderView, rectMake(16, 4, rowH, rowH),
                                gMode == 1 ? "backTapped:" : "reloadTapped:", 0);
        {
            // No spinner in this button: it was a second spinner
            // alongside the pull-to-refresh one (screenshot showed
            // one top-left and one inside the search row). The
            // single visible spinner is gRefreshSpinner below the
            // search row; here the arrow just dims while refreshing.
            id leftSym = symbolImage(gMode == 1 ? "chevron.left" : "arrow.clockwise");
            if (leftSym && responds(leftBtn, "setImage:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    leftBtn, S("setImage:forState:"), leftSym, 0);
            else stylePill(leftBtn, nsstr(gMode == 1 ? "\xe2\x80\xb9" : "\xe2\x86\xbb"), NO);
            if (gMode == 0 && gManualRefreshing) {
                MVB(leftBtn, "setEnabled:", NO);
                MVD(leftBtn, "setAlpha:", 0.45);
            }
        }
        MV1(leftBtn, "setBackgroundColor:", chromeBg(wall != NULL, dark));
        MV1(leftBtn, "setTintColor:", labelColor());
        id ll = M(leftBtn, "layer");
        if (ll) {
            MVD(ll, "setCornerRadius:", rowH / 2);
            MVD(ll, "setBorderWidth:", 1);
            id cg = M(chromeBorder(wall != NULL, dark), "CGColor");
            if (cg && responds(ll, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(ll, S("setBorderColor:"), cg);
        }
        MVB(leftBtn, "setClipsToBounds:", YES);
        id title = (gMode == 1 && gSourceFilter) ? gSourceFilter
            : (gMode == 1 && gFilter == 1)
                ? nsstr("\xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0") // 可更新
                : nsstr("\xe6\xba\x90"); // 源
        id tLbl = makeLabel(gHeaderView, title,
                            rectMake(68, 4 + (rowH - 36) / 2, bounds.size.width - 136, 36),
                            22, YES, labelColor());
        fullText(tLbl, 2);
        if (responds(tLbl, "setTextAlignment:")) MVL(tLbl, "setTextAlignment:", 1);
        id gear = makeButton(gHeaderView,
            rectMake(bounds.size.width - 16 - rowH, 4, rowH, rowH),
            "settingsTapped:", 0);
        id sym = symbolImage("gearshape");
        if (sym && responds(gear, "setImage:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                gear, S("setImage:forState:"), sym, 0);
        else stylePill(gear, nsstr("\xe8\xae\xbe\xe7\xbd\xae"), NO);
        MV1(gear, "setBackgroundColor:", chromeBg(wall != NULL, dark));
        MV1(gear, "setTintColor:", labelColor());
        id gl = M(gear, "layer");
        if (gl) {
            MVD(gl, "setCornerRadius:", rowH / 2);
            MVD(gl, "setBorderWidth:", 1);
            id cg = M(chromeBorder(wall != NULL, dark), "CGColor");
            if (cg && responds(gl, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(gl, S("setBorderColor:"), cg);
        }
        MVB(gear, "setClipsToBounds:", YES);
    }
    // search field
    CGFloat searchY = rowY + rowH + 8;
    if (!gSearchField) {
        id cls = CLS("UITextField");
        gSearchField = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"),
            rectMake(16, searchY, bounds.size.width - 32, 42))) : NULL;
        if (gSearchField) {
            if (responds(gSearchField, "setPlaceholder:"))
                MV1(gSearchField, "setPlaceholder:",
                    nsstr("\xe6\x90\x9c\xe7\xb4\xa2\xe5\x85\xa8\xe9\x83\xa8\xe5\xba\x94\xe7\x94\xa8")); // 搜索全部应用
            MVL(gSearchField, "setBorderStyle:", 3);
            if (responds(gSearchField, "setClearButtonMode:"))
                MVL(gSearchField, "setClearButtonMode:", 1);
            MV1(gSearchField, "setBackgroundColor:", colorRGBA(1, 1, 1, dark ? 0.18 : 0.55));
            id layer = M(gSearchField, "layer");
            if (layer) MVD(layer, "setCornerRadius:", 14);
            MVB(gSearchField, "setClipsToBounds:", YES);
            if (responds(gSearchField, "addTarget:action:forControlEvents:"))
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gSearchField, S("addTarget:action:forControlEvents:"),
                    gHelper, S("searchChanged:"), 1 << 17); // editing changed
            if (responds(gSearchField, "setDelegate:"))
                MV1(gSearchField, "setDelegate:", gHelper);
        }
    }
    // search + 可更新 entry on the same row
    NSInteger ups = updateCount();
    CGFloat searchW = bounds.size.width - 32 - 112;
    if (gSearchField) {
        if (M(gSearchField, "superview") != gOverlay)
            MV1(gOverlay, "addSubview:", gSearchField);
        // Same height/top as the 可更新 pill (36pt at searchY+3):
        // the field used to be 42pt tall, so the row never lined up.
        MVRect(gSearchField, "setFrame:",
               rectMake(16, searchY + 3, searchW, 44));
        MVB(gSearchField, "setHidden:", NO);
        // reassert every refresh: wallpaper toggle must restyle it.
        // Same chrome background as the unfilled pill (was a
        // different white alpha, so the two boxes looked different).
        MV1(gSearchField, "setBackgroundColor:", chromeBg(wall != NULL, dark));
        MV1(gSearchField, "setTextColor:", labelColor());
        MV1(gSearchField, "setTintColor:", labelColor());
        // Unify with the 可更新 pill (stylePill: 14pt regular,
        // labelColor): default field font is larger and the
        // placeholder renders in faint secondary color.
        id searchFont = fontOf(16, NO);
        if (searchFont) MV1(gSearchField, "setFont:", searchFont);
        if (responds(gSearchField, "setAdjustsFontSizeToFitWidth:"))
            MVB(gSearchField, "setAdjustsFontSizeToFitWidth:", NO);
        if (responds(gSearchField, "setMinimumFontSize:"))
            MVD(gSearchField, "setMinimumFontSize:", 16);
        // Own placeholder label: attributedPlaceholder with
        // NSForegroundColor=labelColor still rendered faint grey
        // on device (system placeholder path), so clear the native
        // placeholder and draw 搜索全部应用 ourselves in explicit
        // dark (light mode) / white (dark mode), same 14pt font as
        // the 可更新 pill. Hidden as soon as text is typed
        // (helperSearchChanged toggles it).
        if (responds(gSearchField, "setAttributedPlaceholder:"))
            MV1(gSearchField, "setAttributedPlaceholder:", NULL);
        if (responds(gSearchField, "setPlaceholder:"))
            MV1(gSearchField, "setPlaceholder:", NULL);
        if (!gSearchPlaceholder) {
            id lcls = CLS("UILabel");
            gSearchPlaceholder = lcls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                M(lcls, "alloc"), S("initWithFrame:"),
                rectMake(30, searchY + 3, searchW - 28, 44))) : NULL;
            if (gSearchPlaceholder)
                MVB(gSearchPlaceholder, "setUserInteractionEnabled:", NO);
        }
        if (gSearchPlaceholder) {
            // Sibling of the field in the overlay, NOT a subview of
            // the UITextField: on device a label inside the field
            // never showed (field internal layout covers/removes
            // foreign subviews), leaving an empty search box.
            if (M(gSearchPlaceholder, "superview") != gOverlay)
                MV1(gOverlay, "addSubview:", gSearchPlaceholder);
            MVRect(gSearchPlaceholder, "setFrame:",
                   rectMake(30, searchY + 3, searchW - 28, 44));
            MV1(gSearchPlaceholder, "setText:",
                nsstr("\xe6\x90\x9c\xe7\xb4\xa2\xe5\x85\xa8\xe9\x83\xa8\xe5\xba\x94\xe7\x94\xa8")); // search placeholder
            if (searchFont) MV1(gSearchPlaceholder, "setFont:", searchFont);
            MV1(gSearchPlaceholder, "setTextColor:",
                dark ? colorRGBA(1, 1, 1, 1) : colorRGBA(0, 0, 0, 1));
            MV1(gSearchPlaceholder, "setBackgroundColor:", colorRGBA(0, 0, 0, 0));
            MVD(gSearchPlaceholder, "setAlpha:", 1);
            id curText = M(gSearchField, "text");
            BOOL hasText = curText && responds(curText, "length") &&
                ((NSUInteger (*)(id, SEL))objc_msgSend)(curText, S("length")) > 0;
            MVB(gSearchPlaceholder, "setHidden:", hasText);
            MV1(gOverlay, "bringSubviewToFront:", gSearchPlaceholder);
        }
        id slayer = M(gSearchField, "layer");
        if (slayer) {
            MVD(slayer, "setCornerRadius:", 22); // same as pill (36/2)
            MVD(slayer, "setBorderWidth:", 1);
            id scg = M(chromeBorder(wall != NULL, dark), "CGColor");
            if (scg && responds(slayer, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(slayer, S("setBorderColor:"), scg);
        }
        MVB(gSearchField, "setClipsToBounds:", YES);
    }
    if (gUpdatesBtn) { MV(gUpdatesBtn, "removeFromSuperview"); MV(gUpdatesBtn, "release"); gUpdatesBtn = NULL; }
    {
        id pillTitle = nsstr("\xe5\x8f\xaf\xe6\x9b\xb4\xe6\x96\xb0"); // 可更新
        if (ups >= 0) {
            id numCls = CLS("NSNumber");
            id upsStr = numCls ? M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), ups), "description") : nsstr("");
            pillTitle = M1(M1(pillTitle, "stringByAppendingString:", nsstr(" ")),
                           "stringByAppendingString:", upsStr);
        }
        gUpdatesBtn = retain(makeButton(gOverlay,
            rectMake(16 + searchW + 8, searchY + 3, 104, 44), "updatesTapped:", 0));
        stylePill(gUpdatesBtn, pillTitle, ups > 0);
        { id pf = fontOf(16, NO); id pl = M(gUpdatesBtn, "titleLabel"); if (pf && pl) MV1(pl, "setFont:", pf); }
        // Reassert capsule in every state (incl. count 0 after ignore):
        // actual wallpaper/dark here, never white-on-white.
        MV1(gUpdatesBtn, "setBackgroundColor:", ups > 0
            ? colorRGBA(1.0, 0.45, 0.0, 0.92)
            : chromeBg(wall != NULL, dark));
        id ulayer = M(gUpdatesBtn, "layer");
        if (ulayer) {
            MVD(ulayer, "setCornerRadius:", 22);
            MVD(ulayer, "setBorderWidth:", 1);
            id ucg = M(chromeBorder(wall != NULL, dark), "CGColor");
            if (ucg && responds(ulayer, "setBorderColor:"))
                ((void (*)(id, SEL, id))objc_msgSend)(ulayer, S("setBorderColor:"), ucg);
        }
        MVB(gUpdatesBtn, "setClipsToBounds:", YES);
        MVB(gUpdatesBtn, "setHidden:", NO);
    }
    // content scroll: full-screen like the App page, so cards
    // scroll transparently under the header/search row and the
    // floating tab bar instead of being hard-clipped top/bottom.
    // Header+search height goes in the scroll top inset (cards
    // start at content y=8): UIKit then places the pull-to-
    // refresh spinner below the search row instead of up by the
    // status bar, which is where a zero inset put it.
    CGFloat contentY = searchY + 58;
    gContentTop = contentY;
    if (!gContentScroll) {
        id cls = sourceScrollViewClass();
        gContentScroll = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"),
            bounds)) : NULL;
        if (gContentScroll) {
            MVB(gContentScroll, "setShowsVerticalScrollIndicator:", NO);
            MVB(gContentScroll, "setShowsHorizontalScrollIndicator:", NO);
            MVL(gContentScroll, "setKeyboardDismissMode:", 1); // onDrag
            tuneNativeScroll(gContentScroll, NO);
            MVB(gContentScroll, "setAlwaysBounceVertical:", YES);
            if (responds(gContentScroll, "setContentInsetAdjustmentBehavior:"))
                MVL(gContentScroll, "setContentInsetAdjustmentBehavior:", 2);
            MV1(gContentScroll, "setBackgroundColor:", M(CLS("UIColor"), "clearColor"));
            id rcCls = CLS("UIRefreshControl");
            id rc = rcCls ? M(rcCls, "alloc") : NULL;
            if (rc) rc = ((id (*)(id, SEL))objc_msgSend)(rc, S("init"));
            if (rc) {
                if (responds(rc, "addTarget:action:forControlEvents:"))
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        rc, S("addTarget:action:forControlEvents:"),
                        gHelper, S("reloadTapped:"), 4096);
                // Invisible: pull gesture only. Its own spinner
                // renders up inside the search row on this
                // full-screen scroll view; gRefreshSpinner below
                // the search row is the one visible spinner.
                MV1(rc, "setTintColor:", M(CLS("UIColor"), "clearColor"));
                if (responds(gContentScroll, "setRefreshControl:"))
                    MV1(gContentScroll, "setRefreshControl:", rc);
            }
        }
    }
    if (gContentScroll) {
        if (M(gContentScroll, "superview") != gOverlay)
            MV1(gOverlay, "addSubview:", gContentScroll);
        MVRect(gContentScroll, "setFrame:", bounds);
        // While refreshing reserve a 56pt gap between the search
        // row and the first card for the spinner, so it sits in
        // the gap instead of pressing on the first card.
        CGFloat topInset = gContentTop + (gManualRefreshing ? 56 : 0);
        { EdgeInsets_ in; in.top = topInset; in.left = 0; in.bottom = 0; in.right = 0;
          MVInsets(gContentScroll, "setContentInset:", in); }
        // Resting offset is -topInset; a fresh scroll starts at 0,
        // which would leave cards up under the header/search row.
        if (responds(gContentScroll, "contentOffset") &&
            responds(gContentScroll, "setContentOffset:")) {
            CGPoint off = ((CGPoint (*)(id, SEL))objc_msgSend)(
                gContentScroll, S("contentOffset"));
            if (gManualRefreshing) {
                // Near the top: push cards down into the reserved
                // gap (pull-refresh already has the gap open).
                if (off.y <= -gContentTop + 10 && off.y > -topInset) {
                    off.y = -topInset;
                    if (responds(gContentScroll, "setContentOffset:animated:"))
                        ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
                            gContentScroll, S("setContentOffset:animated:"), off, YES);
                    else
                        ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                            gContentScroll, S("setContentOffset:"), off);
                }
            } else if (off.y <= 0 && off.y > -gContentTop) {
                off.y = -gContentTop;
                ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                    gContentScroll, S("setContentOffset:"), off);
            } else if (off.y < -gContentTop - 54 && off.y > -gContentTop - 58) {
                // Refresh just ended at the reserved-gap resting
                // offset: close the gap back up.
                off.y = -gContentTop;
                if (responds(gContentScroll, "setContentOffset:animated:"))
                    ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
                        gContentScroll, S("setContentOffset:animated:"), off, YES);
                else
                    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                        gContentScroll, S("setContentOffset:"), off);
            }
        }
        MVB(gContentScroll, "setHidden:", NO);
        // pull-to-refresh everywhere incl. updates page / empty
        // state: reassert bounce + refresh control every refresh
        tuneNativeScroll(gContentScroll, NO);
        MVB(gContentScroll, "setAlwaysBounceVertical:", YES);
        MVB(gContentScroll, "setUserInteractionEnabled:", YES);
        if (!gDragSourceCard) MVB(gContentScroll, "setScrollEnabled:", YES);
        id pan = M(gContentScroll, "panGestureRecognizer");
        if (pan) MVB(pan, "setEnabled:", YES);
        if (responds(gContentScroll, "setContentInsetAdjustmentBehavior:"))
            MVL(gContentScroll, "setContentInsetAdjustmentBehavior:", 2);
        id existingRC = M(gContentScroll, "refreshControl");
        if (existingRC && M(existingRC, "superview") != gContentScroll &&
            responds(gContentScroll, "setRefreshControl:"))
            MV1(gContentScroll, "setRefreshControl:", existingRC);
        if (!M(gContentScroll, "refreshControl")) {
            id rcCls = CLS("UIRefreshControl");
            id rc = rcCls ? M(rcCls, "alloc") : NULL;
            if (rc) rc = ((id (*)(id, SEL))objc_msgSend)(rc, S("init"));
            if (rc) {
                if (responds(rc, "addTarget:action:forControlEvents:"))
                    ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                        rc, S("addTarget:action:forControlEvents:"),
                        gHelper, S("reloadTapped:"), 4096);
                MV1(rc, "setTintColor:", M(CLS("UIColor"), "clearColor"));
                if (responds(gContentScroll, "setRefreshControl:"))
                    MV1(gContentScroll, "setRefreshControl:", rc);
            }
        }
        id rcNow = M(gContentScroll, "refreshControl");
        if (rcNow && !gManualRefreshing && responds(rcNow, "isRefreshing") &&
            MB(rcNow, "isRefreshing") && responds(rcNow, "endRefreshing"))
            MV(rcNow, "endRefreshing"); // never leave centre spinner stuck
        if (rcNow && rcNow != gRefreshControl) {
            if (gRefreshControl) MV(gRefreshControl, "release");
            gRefreshControl = retain(rcNow);
        }
        if (rcNow) {
            MVB(rcNow, "setUserInteractionEnabled:", YES);
            // Keep its spinner invisible every rebuild (see above);
            // only gRefreshSpinner shows.
            MV1(rcNow, "setTintColor:", M(CLS("UIColor"), "clearColor"));
        }
        // content scroll on top of wallpaper/shade for gestures,
        // header/search/updates back on top of it
        MV1(gOverlay, "bringSubviewToFront:", gContentScroll);
        if (gHeaderView) MV1(gOverlay, "bringSubviewToFront:", gHeaderView);
        if (gSearchField) MV1(gOverlay, "bringSubviewToFront:", gSearchField);
        if (gSearchPlaceholder) MV1(gOverlay, "bringSubviewToFront:", gSearchPlaceholder);
        if (gUpdatesBtn) MV1(gOverlay, "bringSubviewToFront:", gUpdatesBtn);
    }
    // The one visible refresh spinner: fixed centred below the
    // search row, centred in the reserved gap between the
    // search row and the first card. Reused across rebuilds so
    // its animation does not restart on every refresh pass.
    if (gManualRefreshing) {
        if (!gRefreshSpinner) {
            id cls = CLS("UIView");
            gRefreshSpinner = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                M(cls, "alloc"), S("initWithFrame:"),
                rectMake((bounds.size.width - 44) / 2, gContentTop + 3, 44, 44))) : NULL;
            if (gRefreshSpinner) {
                MVB(gRefreshSpinner, "setUserInteractionEnabled:", NO);
                MVB(gRefreshSpinner, "setClipsToBounds:", YES);
                id spCls = CLS("UIActivityIndicatorView");
                id spinner = spCls ? M(spCls, "alloc") : NULL;
                if (spinner && responds(spinner, "initWithActivityIndicatorStyle:"))
                    spinner = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                        spinner, S("initWithActivityIndicatorStyle:"), 100); // medium
                if (spinner) {
                    MVRect(spinner, "setFrame:", rectMake(10, 10, 24, 24));
                    MVB(spinner, "setHidesWhenStopped:", YES);
                    MV1(gRefreshSpinner, "addSubview:", spinner);
                    MV(spinner, "startAnimating");
                    MV(spinner, "release");
                }
            }
        }
        if (gRefreshSpinner) {
            if (M(gRefreshSpinner, "superview") != gOverlay)
                MV1(gOverlay, "addSubview:", gRefreshSpinner);
            MVRect(gRefreshSpinner, "setFrame:",
                   rectMake((bounds.size.width - 44) / 2, gContentTop + 3, 44, 44));
            MV1(gRefreshSpinner, "setBackgroundColor:", chromeBg(wall != NULL, dark));
            id splayer = M(gRefreshSpinner, "layer");
            if (splayer) {
                MVD(splayer, "setCornerRadius:", 22);
                MVD(splayer, "setBorderWidth:", 1);
                id spcg = M(chromeBorder(wall != NULL, dark), "CGColor");
                if (spcg && responds(splayer, "setBorderColor:"))
                    ((void (*)(id, SEL, id))objc_msgSend)(splayer, S("setBorderColor:"), spcg);
            }
            id subs = M(gRefreshSpinner, "subviews");
            if (MCount(subs) > 0) {
                id spinner = MAt(subs, 0);
                MV1(spinner, "setColor:", labelColor());
                MV(spinner, "startAnimating");
            }
            MVB(gRefreshSpinner, "setHidden:", NO);
            MV1(gOverlay, "bringSubviewToFront:", gRefreshSpinner);
        }
    } else if (gRefreshSpinner) {
        MVB(gRefreshSpinner, "setHidden:", YES);
    }
    gBuiltW = bounds.size.width;
    gBuiltH = bounds.size.height;
    gBuiltMode = gMode; gBuiltFilter = gFilter; gBuiltManual = gManualRefreshing;
    gBuiltDataVersion = gDataVersion; gBuiltCols = gCols; gBuiltWall = gWallOn; gBuiltDark = dark;
    gLastHostView = view;
    if (gBuiltQuery) MV(gBuiltQuery, "release");
    gBuiltQuery = retain(gQuery);
    if (gBuiltSourceFilter) MV(gBuiltSourceFilter, "release");
    gBuiltSourceFilter = retain(gSourceFilter);
    rebuildContent();
    syncPanelFrame(view);
    MV1(view, "bringSubviewToFront:", gOverlay);
    if (gPanelView && !MB(gPanelView, "isHidden"))
        MV1(view, "bringSubviewToFront:", gPanelView);
    gRefreshing = NO;
}
static void refresh(void) {
    // A refresh requested from inside refreshInner (tab hook during
    // rebuild) used to be dropped, leaving stale state until the
    // next appearance. Rerun once (capped), like the App module;
    // the signature skip makes the extra pass cheap when nothing
    // actually changed.
    for (int pass = 0; pass < 3; pass++) {
        gRefreshPending = NO;
        id txn = CLS("CATransaction");
        BOOL wrapped = txn && responds(txn, "begin") && responds(txn, "commit");
        if (wrapped) {
            MV(txn, "begin");
            if (responds(txn, "setDisableActions:")) MVB(txn, "setDisableActions:", YES);
        }
        refreshInner();
        if (wrapped) MV(txn, "commit");
        if (!gRefreshPending) break;
    }
    gRefreshPending = NO;
}
// Coalesce async refresh requests (trait change, tab-hook trailing
// re-assert): several can queue in one runloop turn, one refresh
// at the end of the turn sees the final state.
static BOOL gScheduleRefreshPending = NO;
static void scheduleRefreshCallback(void *ctx) {
    (void)ctx;
    gScheduleRefreshPending = NO;
    refresh();
}
static void scheduleRefresh(void) {
    if (gScheduleRefreshPending) return;
    gScheduleRefreshPending = YES;
    dispatch_async_f(&_dispatch_main_q, NULL, scheduleRefreshCallback);
}

// ---- actions ----
static NSInteger senderTag(id sender) {
    return (sender && responds(sender, "tag"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag")) : -1;
}
static void showInstallAlert(id message) {
    id cls = CLS("UIAlertController");
    if (!cls || !responds(cls, "alertControllerWithTitle:message:preferredStyle:"))
        return;
    id alert = ((id (*)(id, SEL, id, id, NSInteger))objc_msgSend)(
        cls, S("alertControllerWithTitle:message:preferredStyle:"),
        nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xa4\xb1\xe8\xb4\xa5"), // 更新失败
        message, 1);
    id actCls = CLS("UIAlertAction");
    if (alert && actCls &&
        responds(actCls, "actionWithTitle:style:handler:")) {
        id act = ((id (*)(id, SEL, id, NSInteger, id))objc_msgSend)(
            actCls, S("actionWithTitle:style:handler:"),
            nsstr("\xe7\x9f\xa5\xe9\x81\x93\xe4\xba\x86"), 0, NULL); // 知道了
        if (act) MV1(alert, "addAction:", act);
    }
    id vc = findBrowser();
    if (!vc) vc = rootVC();
    // Browser VC is off-window when the user is on another tab:
    // presenting from it defers/loses the alert. Use the visible
    // presenter then; also bound the presented-chain walk.
    if (vc && !M(M(vc, "view"), "window") && !guestForeground()) {
        id vis = topVisibleVC();
        if (vis) vc = vis;
    }
    for (int i = 0; vc && i < 10; i++) {
        id presented = M(vc, "presentedViewController");
        if (!presented || isKind(presented, "UIAlertController")) break;
        vc = presented;
    }
    if (vc && alert && responds(vc, "presentViewController:animated:completion:"))
        ((void (*)(id, SEL, id, BOOL, id))objc_msgSend)(
            vc, S("presentViewController:animated:completion:"), alert, YES, NULL);
}
static id percentEncodeURLString(id t) {
    const char *utf8 = utf8Of(t);
    if (!utf8) return NULL;
    static const char hex[] = "0123456789ABCDEF";
    const char *allowed =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
        "0123456789-._~:/?#[]@!$&'()*+,;=%";
    id out = M(CLS("NSMutableString"), "string");
    if (!out) return NULL;
    for (long i = 0; utf8[i]; i++) {
        unsigned char c = (unsigned char)utf8[i];
        BOOL ok = NO;
        for (int j = 0; allowed[j]; j++)
            if (c == (unsigned char)allowed[j]) { ok = YES; break; }
        char buf[4];
        if (ok) { buf[0] = (char)c; buf[1] = 0; }
        else {
            buf[0] = '%'; buf[1] = hex[c >> 4]; buf[2] = hex[c & 15];
            buf[3] = 0;
        }
        if (responds(out, "appendString:"))
            MV1(out, "appendString:", nsstr(buf));
    }
    return out;
}
static id cleanURLString(id s) {
    if (!nonEmptyStr(s)) return NULL;
    id t = asString(s);
    id ws = M(CLS("NSCharacterSet"), "whitespaceAndNewlineCharacterSet");
    if (ws && responds(t, "stringByTrimmingCharactersInSet:"))
        t = M1(t, "stringByTrimmingCharactersInSet:", ws);
    if (!t || strLen(t) == 0) return NULL;
    if (responds(t, "stringByReplacingOccurrencesOfString:withString:"))
        t = ((id (*)(id, SEL, id, id))objc_msgSend)(t,
            S("stringByReplacingOccurrencesOfString:withString:"),
            nsstr("&amp;"), nsstr("&"));
    return t;
}
static BOOL urlStringHasScheme(id t) {
    const char *u = utf8Of(t);
    if (!u) return NO;
    // scheme ":" before any "/" "?" "#"
    for (long i = 0; u[i]; i++) {
        char c = u[i];
        if (c == ':') return i > 0;
        if (c == '/' || c == '?' || c == '#') return NO;
        BOOL ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.';
        if (!ok) return NO;
    }
    return NO;
}
// Resolve a download/icon link against the source JSON address.
// AltStore sources in the wild use relative downloadURLs
// ("App.ipa", "releases/App.ipa", "../App.ipa", "/files/App.ipa");
// and protocol-relative ones ("//cdn.example.com/App.ipa"). The old
// code required an http(s) scheme, so relative links either vanished
// or were requested against the wrong host -> every candidate 404.
static id resolveURLString(id s, id baseStr) {
    id t = cleanURLString(s);
    if (!t) return NULL;
    id cls = CLS("NSURL");
    if (!cls || !responds(cls, "URLWithString:")) return NULL;
    if (responds(t, "hasPrefix:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(t, S("hasPrefix:"), nsstr("//"))) {
        id base = cleanURLString(baseStr);
        const char *scheme = "https:";
        if (base && responds(base, "hasPrefix:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(
                base, S("hasPrefix:"), nsstr("http://")))
            scheme = "http:";
        t = M1(nsstr(scheme), "stringByAppendingString:", t);
    }
    if (responds(t, "hasPrefix:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(
            t, S("hasPrefix:"), nsstr("altstore://")))
        t = M1(nsstr("https://"), "stringByAppendingString:",
               safeSubstringFrom(t, 11));
    if (!urlStringHasScheme(t)) {
        // "cdn.example.com/App.ipa" (no scheme, domain-like first
        // segment) is a host, not a path relative to the source.
        const char *u = utf8Of(t);
        BOOL domainLike = NO;
        if (u && u[0] != '.' && u[0] != '/') {
            long slash = -1, dot = -1;
            for (long i = 0; u[i]; i++) {
                if (u[i] == '/') { slash = i; break; }
                if (u[i] == '.') dot = i;
            }
            if (slash > 0 && dot > 0 && dot < slash - 1) {
                // exclude file names like "App.ipa/..." (no TLD dot
                // pattern with a further label is still ambiguous;
                // require the segment to contain a known-ish TLD
                // shape: last label 2-6 letters)
                long tld = slash - dot - 1;
                if (tld >= 2 && tld <= 6) domainLike = YES;
                const char *ext = u + dot + 1;
                if ((ext[0]=='i'||ext[0]=='I') && slash-dot-1==3)
                    domainLike = NO; // .ipa as first segment = file
            }
        }
        if (domainLike)
            t = M1(nsstr("https://"), "stringByAppendingString:", t);
    }
    if (urlStringHasScheme(t)) {
        id u = M1(cls, "URLWithString:", t);
        id scheme = u ? M(u, "scheme") : NULL;
        if (u && (strEq(scheme, "http") || strEq(scheme, "https")) &&
            M(u, "host"))
            return u;
        // Percent-encode illegal bytes (spaces, non-ASCII file
        // names, brackets) preserving %XX and URL structure.
        id enc = percentEncodeURLString(t);
        u = enc ? M1(cls, "URLWithString:", enc) : NULL;
        scheme = u ? M(u, "scheme") : NULL;
        if ((strEq(scheme, "http") || strEq(scheme, "https")) &&
            M(u, "host"))
            return u;
        return NULL;
    }
    // Relative link: resolve against the source address (RFC 3986
    // via NSURL relativeToURL:). Base may itself lack a scheme.
    id base = cleanURLString(baseStr);
    if (!base) return NULL;
    if (responds(base, "hasPrefix:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(
            base, S("hasPrefix:"), nsstr("altstore://")))
        base = M1(nsstr("https://"), "stringByAppendingString:",
                  safeSubstringFrom(base, 11));
    if (!urlStringHasScheme(base) &&
        !(responds(base, "hasPrefix:") &&
          ((BOOL (*)(id, SEL, id))objc_msgSend)(
              base, S("hasPrefix:"), nsstr("//"))))
        base = M1(nsstr("https://"), "stringByAppendingString:", base);
    else if (responds(base, "hasPrefix:") &&
             ((BOOL (*)(id, SEL, id))objc_msgSend)(
                 base, S("hasPrefix:"), nsstr("//")))
        base = M1(nsstr("https:"), "stringByAppendingString:", base);
    id baseURL = M1(cls, "URLWithString:", base);
    if (!baseURL || !M(baseURL, "host")) {
        id encBase = percentEncodeURLString(base);
        baseURL = encBase ? M1(cls, "URLWithString:", encBase) : NULL;
    }
    if (!baseURL || !M(baseURL, "host")) return NULL;
    if (!responds(cls, "URLWithString:relativeToURL:")) return NULL;
    id rel = ((id (*)(id, SEL, id, id))objc_msgSend)(
        cls, S("URLWithString:relativeToURL:"), t, baseURL);
    id abs = rel ? M(rel, "absoluteURL") : NULL;
    if (abs && M(abs, "host")) return abs;
    id enc = percentEncodeURLString(t);
    if (!enc) return NULL;
    rel = ((id (*)(id, SEL, id, id))objc_msgSend)(
        cls, S("URLWithString:relativeToURL:"), enc, baseURL);
    abs = rel ? M(rel, "absoluteURL") : NULL;
    return (abs && M(abs, "host")) ? abs : NULL;
}
// GitHub page links are HTML, not IPAs: .../blob/<branch>/<path>
// and .../raw/<branch>/<path> must go through raw.githubusercontent.
// .../releases/download/<tag>/<file> is already a direct asset link
// (302 to release-assets) and is left alone.
// ---- GitHub release link variants ----
// Sources often publish a release URL whose tag/file name does
// not match the actual GitHub release (tag "1.0.7" vs "v1.0.7",
// file "App_1.0.5.ipa" vs "App_1.0.7.ipa"), so every candidate
// 404s. Generate variants: tag with/without the v prefix, and
// file-name version replaced (installed->latest, latest<->vLatest),
// including tag+file combinations. Original stays first.
// Record's source address, falling back to the source list entry
// with the same name (records cached before sourceAddress existed).
static id sourceAddressForRecord(id a) {
    id addr = dictGet(a, "sourceAddress");
    if (nonEmptyStr(addr)) return addr;
    id name = dictGet(a, "source");
    if (!name) return NULL;
    for (NSUInteger i = 0; i < MCount(gSources); i++) {
        id sd = MAt(gSources, i);
        id n = dictGet(sd, "name");
        if (n && responds(n, "isEqualToString:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(
                n, S("isEqualToString:"), name)) {
            id ad = dictGet(sd, "address");
            if (nonEmptyStr(ad)) return ad;
        }
    }
    return NULL;
}
// ---- silent update toast + progress poll ----
// Update runs in the background via LCSVAppUpdater; the grid
// stays put, only a small toast shows progress / completion.
static id gToastView = NULL;
static id gToastLabel = NULL;
static NSInteger gToastGen = 0;
static NSInteger gToastFadingGen = 0;
static id gSilentTimer = NULL;
static id gSilentName = NULL;
static double gSilentStart = 0;
static BOOL gSilentSawBusy = NO;
static void showToast(id text) {
    id view = hostView();
    if (!view) return;
    CGRect b = MRect(view, "bounds");
    if (b.size.width <= 0) return;
    if (!gToastView) {
        id cls = CLS("UIView");
        gToastView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"), rectMake(0, 0, 10, 10))) : NULL;
        if (!gToastView) return;
        MV1(gToastView, "setBackgroundColor:", colorRGBA(0, 0, 0, 0.72));
        id layer = M(gToastView, "layer");
        if (layer) MVD(layer, "setCornerRadius:", 18);
        MVB(gToastView, "setClipsToBounds:", YES);
        MVB(gToastView, "setUserInteractionEnabled:", NO);
        gToastLabel = retain(makeLabel(gToastView, nsstr(""),
            rectMake(16, 0, 10, 36), 14, NO, colorRGBA(1, 1, 1, 1)));
        fullText(gToastLabel, 2);
        if (gToastLabel) MVL(gToastLabel, "setTextAlignment:", 1);
    }
    CGFloat w = b.size.width - 64;
    if (w > 340) w = 340;
    MVRect(gToastView, "setFrame:",
           rectMake((b.size.width - w) / 2, b.size.height - 150, w, 36));
    if (gToastLabel) {
        MVRect(gToastLabel, "setFrame:", rectMake(16, 0, w - 32, 36));
        MV1(gToastLabel, "setText:", text ? text : nsstr(""));
    }
    BOOL wasHidden = MB(gToastView, "isHidden") ||
        M(gToastView, "superview") != view ||
        gToastFadingGen == gToastGen;
    if (gToastFadingGen == gToastGen) {
        id layer = M(gToastView, "layer");
        if (layer && responds(layer, "removeAnimationForKey:"))
            MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastOut"));
        gToastFadingGen = 0;
    }
    gToastGen++; // any pending fade-out completion is now stale
    if (M(gToastView, "superview") != view) {
        MV(gToastView, "removeFromSuperview");
        MV1(view, "addSubview:", gToastView);
    }
    MVB(gToastView, "setHidden:", NO);
    // Progress ticks call this every percent: only restack when
    // something else actually covered the toast.
    id subs = M(view, "subviews");
    if (MCount(subs) == 0 || MAt(subs, MCount(subs) - 1) != gToastView)
        MV1(view, "bringSubviewToFront:", gToastView);
    if (wasHidden) {
        // Gentle fade-in on appear only; text updates stay instant
        // so progress numbers never lag behind the download.
        id layer = M(gToastView, "layer");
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
}
static void hideToast(void) {
    // Immediate hide for cleanup paths (leaving the page etc.);
    // bumping the generation makes a pending fade-out a no-op.
    gToastGen++;
    gToastFadingGen = 0;
    if (gToastView) {
        id layer = M(gToastView, "layer");
        if (layer && responds(layer, "removeAnimationForKey:"))
            MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastOut"));
        MVB(gToastView, "setHidden:", YES);
    }
}
static void helperToastFadeDone(id self, SEL cmd, id genNum);
static void hideToastAnimated(void) {
    // Timed expiry only: symmetric 0.18s easeIn fade-out instead
    // of vanishing in one frame. Presentation-only CA animation,
    // generation-guarded so a re-show mid-fade wins.
    if (!gToastView || MB(gToastView, "isHidden")) return;
    id layer = M(gToastView, "layer");
    id animCls = CLS("CABasicAnimation");
    id anim = (animCls && responds(animCls, "animationWithKeyPath:"))
        ? M1(animCls, "animationWithKeyPath:", nsstr("opacity")) : NULL;
    if (!layer || !anim || !gHelper ||
        !responds(gHelper, "performSelector:withObject:afterDelay:")) {
        hideToast();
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
    gToastFadingGen = gToastGen;
    id genNum = (numCls && responds(numCls, "numberWithInteger:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), gToastGen) : NULL;
    ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
        gHelper, S("performSelector:withObject:afterDelay:"),
        S("toastFadeDone:"), genNum, 0.18);
}
static void helperToastFadeDone(id self, SEL cmd, id genNum) {
    (void)self; (void)cmd;
    NSInteger gen = (genNum && responds(genNum, "integerValue"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(genNum, S("integerValue")) : 0;
    if (gen != gToastGen || !gToastView) return;
    MVB(gToastView, "setHidden:", YES);
    id layer = M(gToastView, "layer");
    if (layer && responds(layer, "removeAnimationForKey:"))
        MV1(layer, "removeAnimationForKey:", nsstr("lcsgToastOut"));
    if (gToastFadingGen == gen) gToastFadingGen = 0;
}
// Verified against the uploaded LCSourceView.dylib (read-only):
// class LCSVAppUpdater, +shared (@16@0:8), -start:automatic:
// (v28@0:8@16B24), -busy / -signerUnavailable (B16@0:8),
// -status (@16@0:8). -[LCSVBrowser install:] itself calls
// [[LCSVAppUpdater shared] start:@[app] automatic:NO].
// The exact-name lookup still failed on device ("找不到原版更新
// 入口"), so do not rely on it alone: enumerate every registered
// class and match by name suffix and/or method signature. This
// also covers module-prefixed / renamed classes in other
// LCSourceView builds. Method presence is checked with
// class_getClassMethod/class_getInstanceMethod directly instead
// of respondsToSelector: on the class object.
static BOOL clsHasClassMethod(id cls, const char *sel) {
    // Class methods are instance methods of the metaclass.
    return cls && class_getInstanceMethod(object_getClass(cls), S(sel)) != NULL;
}
static BOOL clsHasInstMethod(id cls, const char *sel) {
    return cls && class_getInstanceMethod((Class)cls, S(sel)) != NULL;
}
static BOOL nameHasSuffix(const char *name, const char *suffix) {
    if (!name || !suffix) return NO;
    unsigned long n = 0, m = 0;
    while (name[n]) n++;
    while (suffix[m]) m++;
    if (m > n) return NO;
    return strcmp(name + n - m, suffix) == 0;
}
// ---- actively load LCSourceView if its classes are absent ----
// Device diagnostic "updater:- app:0 browser:0": NONE of the
// original plugin's classes are registered in this process, so
// no lookup strategy can find them -- the host simply has not
// loaded LCSourceView (deleted/disabled/not injected this run),
// while our grid reads sources over the network on its own.
// Before updating, find the plugin file in the host Tweaks
// folders and dlopen it so its classes register. Candidates are
// identified by filename (SourceView/LCSV) or, for renamed
// builds, by the LCSVAppUpdater marker inside the binary; our
// own dylibs are skipped (they contain that string too).
static id gSourceLoadDiag = NULL; // shown in failure alert
static BOOL gSourceLoadTried = NO;
static BOOL containsCI(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return NO;
    for (const char *h = hay; *h; h++) {
        const char *a = h, *b = needle;
        while (*a && *b) {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca += 32;
            if (cb >= 'A' && cb <= 'Z') cb += 32;
            if (ca != cb) break;
            a++; b++;
        }
        if (!*b) return YES;
    }
    return NO;
}
static BOOL sourceClassesPresent(void) {
    return CLS("LCSVAppUpdater") || CLS("LCSVApp") || CLS("LCSVStore");
}
static void setLoadDiag(id s) {
    if (gSourceLoadDiag) MV(gSourceLoadDiag, "release");
    gSourceLoadDiag = retain(s ? s : nsstr("dl:-"));
}
static BOOL fileContainsMarker(id path) {
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id attrs = (fm && responds(fm, "attributesOfItemAtPath:error:"))
        ? ((id (*)(id, SEL, id, id *))objc_msgSend)(
              fm, S("attributesOfItemAtPath:error:"), path, NULL) : NULL;
    id size = dictGet(attrs, "NSFileSize");
    if (size && responds(size, "unsignedLongLongValue") &&
        ((unsigned long long (*)(id, SEL))objc_msgSend)(
            size, S("unsignedLongLongValue")) > 33554432ULL)
        return NO; // >32MB: not a source tweak, don't slurp it
    id dataCls = CLS("NSData");
    id data = (dataCls && responds(dataCls, "dataWithContentsOfFile:"))
        ? M1(dataCls, "dataWithContentsOfFile:", path) : NULL;
    if (!data || !responds(data, "bytes") || !responds(data, "length"))
        return NO;
    const unsigned char *bytes =
        ((const unsigned char *(*)(id, SEL))objc_msgSend)(data, S("bytes"));
    NSUInteger len =
        ((NSUInteger (*)(id, SEL))objc_msgSend)(data, S("length"));
    const char *marker = "LCSVAppUpdater";
    NSUInteger mlen = 14;
    if (!bytes || len < mlen) return NO;
    for (NSUInteger i = 0; i + mlen <= len; i++) {
        NSUInteger j = 0;
        while (j < mlen && bytes[i + j] == (unsigned char)marker[j]) j++;
        if (j == mlen) return YES;
    }
    return NO;
}
static void collectDylibs(id dir, int depth, id out) {
    if (!dir || depth > 3 || MCount(out) > 200) return;
    id entries = dirEntries(dir);
    id fm = M(CLS("NSFileManager"), "defaultManager");
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id name = MAt(entries, i);
        const char *n = utf8Of(name);
        if (!n) continue;
        id path = M1(dir, "stringByAppendingPathComponent:", name);
        BOOL isDir = NO;
        BOOL exists = (fm && responds(fm, "fileExistsAtPath:isDirectory:"))
            ? ((BOOL (*)(id, SEL, id, BOOL *))objc_msgSend)(
                  fm, S("fileExistsAtPath:isDirectory:"), path, &isDir)
            : fileExists(path);
        if (!exists) continue;
        if (isDir) { collectDylibs(path, depth + 1, out); continue; }
        if (!containsCI(n, ".dylib")) continue;
        if (containsCI(n, "LCSourcesGrid") || containsCI(n, "LCGridAll") ||
            containsCI(n, "LCSimpleGrid"))
            continue; // ours: contains the marker string itself
        if (responds(out, "containsObject:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(out, S("containsObject:"), path))
            continue;
        arrAdd(out, path);
    }
}
static int dylibScore(const char *path) {
    int score = 3;
    if (containsCI(path, "sourceview")) score = 0;
    else if (containsCI(path, "lcsv")) score = 1;
    else if (containsCI(path, "source")) score = 2;
    if (containsCI(path, ".disabled")) score += 10; // enabled first
    return score;
}
static BOOL ensureSourcePluginLoaded(BOOL force) {
    if (sourceClassesPresent()) { setLoadDiag(nsstr("dl:loaded")); return YES; }
    if (gSourceLoadTried && !force) return NO;
    gSourceLoadTried = YES;
    typedef void *(*DlopenFn)(const char *, int);
    typedef const char *(*DlerrorFn)(void);
    DlopenFn dlopenFn = (DlopenFn)dlsym((void *)-2, "dlopen");
    DlerrorFn dlerrorFn = (DlerrorFn)dlsym((void *)-2, "dlerror");
    if (!dlopenFn) { setLoadDiag(nsstr("dl:nodlopen")); return NO; }
    // 1) Already-loaded images: if a SourceView image is mapped
    //    but its classes did not register, dlopen its path again.
    typedef unsigned int (*ImageCountFn)(void);
    typedef const char *(*ImageNameFn)(unsigned int);
    ImageCountFn imageCount =
        (ImageCountFn)dlsym((void *)-2, "_dyld_image_count");
    ImageNameFn imageName =
        (ImageNameFn)dlsym((void *)-2, "_dyld_get_image_name");
    if (imageCount && imageName) {
        unsigned int n = imageCount();
        for (unsigned int i = 0; i < n; i++) {
            const char *img = imageName(i);
            if (!img) continue;
            if (!containsCI(img, "sourceview") && !containsCI(img, "lcsv"))
                continue;
            if (containsCI(img, "LCSourcesGrid") ||
                containsCI(img, "LCGridAll") ||
                containsCI(img, "LCSimpleGrid"))
                continue;
            dlopenFn(img, 2 | 8); // RTLD_NOW | RTLD_GLOBAL
            if (sourceClassesPresent()) {
                setLoadDiag(M1(nsstr("dl:img:"), "stringByAppendingString:",
                               M(nsstr(img), "lastPathComponent")));
                return YES;
            }
        }
    }
    // 2) Host Tweaks folders (global tweaks live in Documents/
    //    Tweaks and/or the app-group LiveContainer/Tweaks; the
    //    original plugin itself references "Tweaks" and
    //    "LiveContainer/Tweaks").
    id dirs = newArray();
    id docs = documentsPath();
    arrAdd(dirs, pathJoin(docs, "Tweaks"));
    arrAdd(dirs, pathJoin(pathJoin(docs, "LiveContainer"), "Tweaks"));
    id utils = CLS("LCSharedUtils");
    id groupPath = utils ? asString(M(utils, "appGroupPath")) : NULL;
    if (!groupPath) {
        id fm = M(CLS("NSFileManager"), "defaultManager");
        id gid = utils ? asString(M(utils, "appGroupID")) : NULL;
        if (!gid) gid = nsstr("group.com.SideStore.SideStore");
        if (fm && gid && responds(fm, "containerURLForSecurityApplicationGroupIdentifier:"))
            groupPath = asString(M(M1(fm,
                "containerURLForSecurityApplicationGroupIdentifier:", gid), "path"));
    }
    if (groupPath) {
        arrAdd(dirs, pathJoin(groupPath, "Tweaks"));
        arrAdd(dirs, pathJoin(pathJoin(groupPath, "LiveContainer"), "Tweaks"));
    }
    typedef id (*HomeFn)(void);
    HomeFn homeFn = (HomeFn)dlsym((void *)-2, "NSHomeDirectory");
    id home = homeFn ? homeFn() : NULL;
    if (home) {
        arrAdd(dirs, pathJoin(home, "Tweaks"));
        arrAdd(dirs, pathJoin(pathJoin(home, "Documents"), "Tweaks"));
        arrAdd(dirs, pathJoin(pathJoin(pathJoin(home, "Library"),
                                       "LiveContainer"), "Tweaks"));
    }
    id bundle = M(CLS("NSBundle"), "mainBundle");
    id bundlePath = bundle ? asString(M(bundle, "bundlePath")) : NULL;
    if (bundlePath) {
        arrAdd(dirs, pathJoin(bundlePath, "Tweaks"));
        arrAdd(dirs, pathJoin(bundlePath, "Frameworks"));
        arrAdd(dirs, pathJoin(M(bundlePath, "stringByDeletingLastPathComponent"),
                              "Tweaks"));
    }
    id exePath = bundle ? asString(M(bundle, "executablePath")) : NULL;
    if (exePath) {
        id exeDir = M(exePath, "stringByDeletingLastPathComponent");
        arrAdd(dirs, pathJoin(exeDir, "Tweaks"));
        // @executable_path/../../Tweaks (original plugin rpath)
        arrAdd(dirs, pathJoin(M(M(exeDir, "stringByDeletingLastPathComponent"),
                                "stringByDeletingLastPathComponent"), "Tweaks"));
    }
    id candidates = newArray();
    for (NSUInteger i = 0; i < MCount(dirs); i++)
        collectDylibs(MAt(dirs, i), 0, candidates);
    // Best filename first (insertion sort; list is small).
    for (NSUInteger i = 1; i < MCount(candidates); i++) {
        id cur = retain(MAt(candidates, i));
        int cs = dylibScore(utf8Of(cur));
        NSInteger j = (NSInteger)i - 1;
        while (j >= 0 && dylibScore(utf8Of(MAt(candidates, (NSUInteger)j))) > cs) {
            ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
                candidates, S("replaceObjectAtIndex:withObject:"),
                (NSUInteger)(j + 1), MAt(candidates, (NSUInteger)j));
            j--;
        }
        ((void (*)(id, SEL, NSUInteger, id))objc_msgSend)(
            candidates, S("replaceObjectAtIndex:withObject:"),
            (NSUInteger)(j + 1), cur);
        MV(cur, "release");
    }
    const char *lastErr = NULL;
    id lastFile = NULL;
    for (NSUInteger i = 0; i < MCount(candidates); i++) {
        id path = MAt(candidates, i);
        const char *p = utf8Of(path);
        if (!p) continue;
        // Unrelated tweaks: only load if the binary itself
        // carries the updater class (renamed LCSourceView).
        if (dylibScore(p) >= 3 && !fileContainsMarker(path)) continue;
        void *handle = dlopenFn(p, 2 | 8); // RTLD_NOW | RTLD_GLOBAL
        if (handle && sourceClassesPresent()) {
            setLoadDiag(M1(nsstr("dl:"), "stringByAppendingString:",
                           M(path, "lastPathComponent")));
            return YES;
        }
        if (!handle && dlerrorFn) { lastErr = dlerrorFn(); lastFile = path; }
    }
    if (lastFile) {
        id diag = M1(nsstr("dlerr:"), "stringByAppendingString:",
                     M(lastFile, "lastPathComponent"));
        if (lastErr) {
            id err = nsstr(lastErr);
            if (err && responds(err, "length") &&
                ((NSUInteger (*)(id, SEL))objc_msgSend)(err, S("length")) > 120 &&
                responds(err, "substringToIndex:"))
                err = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
                    err, S("substringToIndex:"), 120);
            diag = M1(M1(diag, "stringByAppendingString:", nsstr(" ")),
                      "stringByAppendingString:", err ? err : nsstr(""));
        }
        setLoadDiag(diag);
    } else {
        // No candidate file at all: plugin not installed in any
        // Tweaks folder we can see.
        setLoadDiag(nsstr("dl:none"));
    }
    return sourceClassesPresent();
}
// kind: 0 = app updater, 1 = app model class
static id findLCSVClass(int kind) {
    const char *exact = kind == 0 ? "LCSVAppUpdater" : "LCSVApp";
    id cls = CLS(exact);
    if (cls) return cls;
    // Classes absent entirely: dlopen the plugin file first
    // (once; installAppAtIndex force-retries before updating).
    ensureSourcePluginLoaded(NO);
    cls = CLS(exact);
    if (cls) return cls;
    typedef Class *(*CopyClassListFn)(unsigned int *);
    CopyClassListFn copyList =
        (CopyClassListFn)dlsym((void *)-2, "objc_copyClassList");
    if (!copyList) return NULL;
    unsigned int count = 0;
    Class *list = copyList(&count);
    if (!list) return NULL;
    id byName = NULL, bySig = NULL;
    for (unsigned int i = 0; i < count; i++) {
        Class c = list[i];
        const char *name = c ? class_getName(c) : NULL;
        if (!name) continue;
        if (kind == 0) {
            BOOL sig = clsHasClassMethod((id)c, "shared") &&
                clsHasInstMethod((id)c, "start:automatic:") &&
                clsHasInstMethod((id)c, "busy") &&
                clsHasInstMethod((id)c, "status");
            if (!sig) continue;
            if (nameHasSuffix(name, "AppUpdater")) { byName = (id)c; break; }
            if (!bySig && strstr(name, "LCSV")) bySig = (id)c;
        } else {
            BOOL sig = clsHasInstMethod((id)c, "setBundleID:") &&
                clsHasInstMethod((id)c, "setDownload:") &&
                clsHasInstMethod((id)c, "setVersion:");
            if (!sig) continue;
            if (nameHasSuffix(name, "LCSVApp")) { byName = (id)c; break; }
            if (!bySig && strstr(name, "LCSV")) bySig = (id)c;
        }
    }
    {
        typedef void (*FreeFn)(void *);
        FreeFn freeFn = (FreeFn)dlsym((void *)-2, "free");
        if (freeFn) freeFn(list);
    }
    return byName ? byName : bySig;
}
static id gUpdaterCache = NULL;
static id silentUpdater(void) {
    if (gUpdaterCache) return gUpdaterCache;
    id cls = findLCSVClass(0);
    if (!cls) return NULL;
    // Singleton accessor: +shared in the verified build; try the
    // usual spellings, calling directly once the method exists.
    const char *accessors[] = {"shared", "sharedInstance",
                               "sharedUpdater", "defaultUpdater", NULL};
    id up = NULL;
    for (int i = 0; accessors[i] && !up; i++) {
        if (clsHasClassMethod(cls, accessors[i]))
            up = ((id (*)(id, SEL))objc_msgSend)(cls, S(accessors[i]));
    }
    if (!up) up = M(M(cls, "alloc"), "init");
    if (up && clsHasInstMethod((id)object_getClass(up), "start:automatic:"))
        gUpdaterCache = retain(up);
    return gUpdaterCache;
}
static void notifyAppInstalled(void);
static void silentFinish(id text) {
    if (gSilentTimer) { MV(gSilentTimer, "invalidate"); MV(gSilentTimer, "release"); gSilentTimer = NULL; }
    showToast(text);
    // auto-hide after a few seconds via a one-shot timer
    id tcls = CLS("NSTimer");
    if (tcls && gHelper && responds(tcls, "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:")) {
        gSilentTimer = retain(((id (*)(id, SEL, double, id, SEL, id, BOOL))objc_msgSend)(
            tcls, S("scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"),
            3.0, gHelper, S("silentHideToast:"), NULL, NO));
    }
    refreshInstalledFields(); // recomputes counts itself
    notifyAppInstalled();
    gDataVersion++;
    refresh();
}
static void helperSilentHideToast(id self, SEL cmd, id timer) {
    (void)self; (void)cmd; (void)timer;
    if (gSilentTimer) { MV(gSilentTimer, "release"); gSilentTimer = NULL; }
    // A download-progress toast may have taken over since this
    // timer was armed; re-show progress instead of fading it.
    if (dlActiveCount() > 0) { dlReshowProgress(); return; }
    hideToastAnimated();
}
static void helperSilentPoll(id self, SEL cmd, id timer) {
    (void)self; (void)cmd; (void)timer;
    id up = silentUpdater();
    BOOL busy = up ? MB(up, "busy") : NO;
    if (busy) gSilentSawBusy = YES;
    double elapsed = nowSeconds() - gSilentStart;
    if (busy && elapsed < 900) {
        id status = up ? asString(M(up, "status")) : NULL;
        if (status && responds(status, "length") &&
            ((NSUInteger (*)(id, SEL))objc_msgSend)(status, S("length")) > 0)
            showToast(status);
        return;
    }
    // Done: busy cleared after running, never started, or timeout.
    if (!gSilentSawBusy && elapsed < 6) return; // give it a moment
    id name = gSilentName ? gSilentName : nsstr("");
    id msg = M1(nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x9a"), // 更新完成：
                "stringByAppendingString:", name);
    if (up && MB(up, "signerUnavailable"))
        msg = nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe7\xad\xbe\xe5\x90\x8d\xe5\x99\xa8\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8"); // 更新失败：签名器不可用
    silentFinish(msg);
}
// ---- self-contained silent update (no LCSourceView needed) ----
// Device diagnostic was dl:none: the original source plugin file
// is not installed, so LCSVAppUpdater can never be found. This
// path downloads the IPA itself (NSURLSession delegate, bottom
// toast progress) and installs it through host interfaces found
// by enumerating registered classes, in order:
//   1. host extract() C symbol + LCAppInfo
//      patchExecAndSignIfNeed... (upstream LiveContainer: unpack,
//      replace the installed bundle in place, patch + sign with
//      the host certificate; old LCAppInfo.plist settings/dataUUID
//      preserved, LCPatchRevision reset so the new executable is
//      patched, rollback to the old bundle if signing fails)
//   2. a direct host install selector found by enumeration
//      (VC tree / singleton / class method, URL or path argument)
//   3. InstallAppNotification with {"url": fileURL} (upstream
//      LCAppListView / LCAltStoreSourcesView install entry),
//      completion detected by polling the installed version
// Never opens a website. Failure alerts list exactly which host
// pieces were found/missing and where the downloaded IPA was kept.
static BOOL gSelfBusy = NO;
static id gSelfName = NULL, gSelfBundle = NULL, gSelfVersion = NULL;
static id gSelfWorkDir = NULL, gSelfDestPath = NULL, gSelfDiag = NULL;
static id gSelfSession = NULL, gSelfTask = NULL, gSelfError = NULL;
static id gSelfCandidates = NULL; // [NSURL] latest-entry first
static NSInteger gSelfCandidateIndex = 0;
static NSInteger gSelfRetryCount = 0; // retries of the SAME original link
static id gSelfTargetPath = NULL, gSelfBackupPath = NULL;
static id gSelfInitialVersion = NULL;
static BOOL gSelfDownloadDone = NO;
static NSInteger gSelfStage = 0; // 0 download, 1 unpack/sign, 2 host poll
static NSInteger gSelfHTTPStatus = 0;
static id gSelfRedirectURL = NULL; // Location if 3xx not followed
static BOOL gSelfRedirectTried = NO;
static id gSelfPrimaryReason = NULL; // first install-stage failure
static NSInteger gSelfInstallMode = 0; // 0 replace(keep data) 1 install as new
static long long gSelfExpectedBytes = -1; // Content-Length / expected total
static long long gSelfResumeOffset = 0;   // bytes already in dest file
static id gSelfResumeData = NULL;         // NSURLSession resume data
static BOOL gSelfResumeDataUsed = NO;     // task built from resume data
static BOOL gSelfRetryPending = NO;       // delayed reconnect scheduled
static NSUInteger gSelfBgTask = 0;        // bridge until retry starts
static id gPendingRecord = NULL, gPendingCandidates = NULL;
static BOOL gAwaitingInstallChoice = NO; // IPA downloaded, panel shown
static void helperUpdateChoice(id self, SEL cmd, id sender);
static NSInteger gSelfLastPct = -1;
static double gSelfStart = 0;
static id gSelfPollTimer = NULL;
static id gDirectTarget = NULL, gDirectSelector = NULL, gDirectClassName = NULL;
static BOOL gHostEnumerated = NO; // full class scan done once, cached
static BOOL gSelfInstallTriggered = NO; // host installer already invoked
static NSInteger gDirectArgKind = 0; // 1 = NSURL, 2 = path NSString
static BOOL gHostExtract = NO, gHostAppInfo = NO, gHostSign = NO;
static BOOL gHostNotifyEvidence = NO;
// ---- concurrent downloads ----
// The gSelf* globals above are the CURRENT job's working set.
// Every download is a job dict in gDlJobs; delegate callbacks
// (main queue, so strictly serial) load their job into the
// globals, run the existing single-job logic, then save back.
// That gives simultaneous downloads without rewriting the
// validate/retry/install path per job. Downloads run on one
// shared BACKGROUND NSURLSession: leaving the source page,
// switching tabs, backgrounding or locking the device does
// not stop them, and recreating the session with the same
// identifier on host relaunch reconnects pending callbacks.
static id gDlJobs = NULL;      // NSNumber id -> job dict
static id gDlCurrent = NULL;   // job dict loaded into gSelf*
static NSInteger gDlNextId = 1;
static id gDlSession = NULL;   // shared background session
static id gDlToastText = NULL; // last progress toast
static id gDlFinishedDests = NULL; // tombstones: finished jobs must not revive
static double gHostInstallNextAt = 0; // serialize host installs
static id dlNumI(NSInteger v) {
    id c = CLS("NSNumber");
    return (c && responds(c, "numberWithInteger:"))
        ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(c, S("numberWithInteger:"), v) : NULL;
}
static id dlNumLL(long long v) {
    id c = CLS("NSNumber");
    return (c && responds(c, "numberWithLongLong:"))
        ? ((id (*)(id, SEL, long long))objc_msgSend)(c, S("numberWithLongLong:"), v) : NULL;
}
static id dlNumD(double v) {
    id c = CLS("NSNumber");
    return (c && responds(c, "numberWithDouble:"))
        ? ((id (*)(id, SEL, double))objc_msgSend)(c, S("numberWithDouble:"), v) : NULL;
}
static NSInteger dlInt(id job, const char *k, NSInteger dflt) {
    id v = dictGet(job, k);
    return (v && responds(v, "integerValue"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(v, S("integerValue")) : dflt;
}
static long long dlLL(id job, const char *k, long long dflt) {
    id v = dictGet(job, k);
    return (v && responds(v, "longLongValue"))
        ? ((long long (*)(id, SEL))objc_msgSend)(v, S("longLongValue")) : dflt;
}
static double dlDbl(id job, const char *k) {
    id v = dictGet(job, k);
    return (v && responds(v, "doubleValue"))
        ? ((double (*)(id, SEL))objc_msgSend)(v, S("doubleValue")) : 0;
}
static void dlSetObj(id job, const char *k, id v) {
    if (!job) return;
    if (v) dictSet(job, k, v);
    else if (responds(job, "removeObjectForKey:"))
        MV1(job, "removeObjectForKey:", keyStr(k));
}
static NSInteger dlActiveCount(void) { return (NSInteger)MCount(gDlJobs); }
static void dlSave(void) {
    id job = gDlCurrent;
    if (!job || !gDlJobs) return;
    // Job already finished/removed (cleanup): do not resurrect.
    id jid = dictGet(job, "id");
    if (!jid || M1(gDlJobs, "objectForKey:", jid) != job) return;
    dlSetObj(job, "name", gSelfName);
    dlSetObj(job, "bundle", gSelfBundle);
    dlSetObj(job, "version", gSelfVersion);
    dlSetObj(job, "workDir", gSelfWorkDir);
    dlSetObj(job, "dest", gSelfDestPath);
    dlSetObj(job, "diag", gSelfDiag);
    dlSetObj(job, "session", gSelfSession);
    dlSetObj(job, "task", gSelfTask);
    dlSetObj(job, "error", gSelfError);
    dlSetObj(job, "candidates", gSelfCandidates);
    dictSet(job, "candIdx", dlNumI(gSelfCandidateIndex));
    dictSet(job, "retry", dlNumI(gSelfRetryCount));
    dlSetObj(job, "target", gSelfTargetPath);
    dlSetObj(job, "backup", gSelfBackupPath);
    dlSetObj(job, "initVer", gSelfInitialVersion);
    dictSet(job, "dlDone", dlNumI(gSelfDownloadDone ? 1 : 0));
    dictSet(job, "stage", dlNumI(gSelfStage));
    dictSet(job, "http", dlNumI(gSelfHTTPStatus));
    dlSetObj(job, "redirect", gSelfRedirectURL);
    dictSet(job, "redirectTried", dlNumI(gSelfRedirectTried ? 1 : 0));
    dlSetObj(job, "primary", gSelfPrimaryReason);
    dictSet(job, "mode", dlNumI(gSelfInstallMode));
    dictSet(job, "expected", dlNumLL(gSelfExpectedBytes));
    dictSet(job, "resumeOffset", dlNumLL(gSelfResumeOffset));
    dlSetObj(job, "resumeData", gSelfResumeData);
    dictSet(job, "resumeDataUsed", dlNumI(gSelfResumeDataUsed ? 1 : 0));
    dictSet(job, "retryPending", dlNumI(gSelfRetryPending ? 1 : 0));
    dictSet(job, "bgTask", dlNumI((NSInteger)gSelfBgTask));
    dictSet(job, "awaiting", dlNumI(gAwaitingInstallChoice ? 1 : 0));
    dictSet(job, "lastPct", dlNumI(gSelfLastPct));
    dictSet(job, "start", dlNumD(gSelfStart));
    dictSet(job, "triggered", dlNumI(gSelfInstallTriggered ? 1 : 0));
    dictSet(job, "busy", dlNumI(gSelfBusy ? 1 : 0));
}
static void dlLoad(id job) {
    if (gDlCurrent && gDlCurrent != job) dlSave();
    gDlCurrent = job;
    if (!job) { gSelfBusy = NO; return; }
    gSelfName = dictGet(job, "name");
    gSelfBundle = dictGet(job, "bundle");
    gSelfVersion = dictGet(job, "version");
    gSelfWorkDir = dictGet(job, "workDir");
    gSelfDestPath = dictGet(job, "dest");
    gSelfDiag = dictGet(job, "diag");
    gSelfSession = dictGet(job, "session");
    gSelfTask = dictGet(job, "task");
    gSelfError = dictGet(job, "error");
    gSelfCandidates = dictGet(job, "candidates");
    gSelfCandidateIndex = dlInt(job, "candIdx", 0);
    gSelfRetryCount = dlInt(job, "retry", 0);
    gSelfTargetPath = dictGet(job, "target");
    gSelfBackupPath = dictGet(job, "backup");
    gSelfInitialVersion = dictGet(job, "initVer");
    gSelfDownloadDone = dlInt(job, "dlDone", 0) != 0;
    gSelfStage = dlInt(job, "stage", 0);
    gSelfHTTPStatus = dlInt(job, "http", 0);
    gSelfRedirectURL = dictGet(job, "redirect");
    gSelfRedirectTried = dlInt(job, "redirectTried", 0) != 0;
    gSelfPrimaryReason = dictGet(job, "primary");
    gSelfInstallMode = dlInt(job, "mode", 0);
    gSelfExpectedBytes = dlLL(job, "expected", -1);
    gSelfResumeOffset = dlLL(job, "resumeOffset", 0);
    gSelfResumeData = dictGet(job, "resumeData");
    gSelfResumeDataUsed = dlInt(job, "resumeDataUsed", 0) != 0;
    gSelfRetryPending = dlInt(job, "retryPending", 0) != 0;
    gSelfBgTask = (NSUInteger)dlInt(job, "bgTask", 0);
    gAwaitingInstallChoice = dlInt(job, "awaiting", 0) != 0;
    gSelfLastPct = dlInt(job, "lastPct", -1);
    gSelfStart = dlDbl(job, "start");
    gSelfInstallTriggered = dlInt(job, "triggered", 0) != 0;
    gSelfBusy = dlInt(job, "busy", 0) != 0;
}
static id dlJobForTask(id task) {
    if (!task) return NULL;
    if (gDlJobs) {
        id jobs = M(gDlJobs, "allValues");
        for (NSUInteger i = 0; i < MCount(jobs); i++) {
            id job = MAt(jobs, i);
            if (dictGet(job, "task") == task) return job;
        }
    }
    // Host was killed/background-closed while the background
    // session kept downloading: on relaunch the session is
    // recreated (installCallback) and pending callbacks arrive
    // for tasks this process never started. Rebuild the job
    // from the taskDescription stamped at download start so
    // didFinish can still move + install the IPA.
    id desc = responds(task, "taskDescription") ? M(task, "taskDescription") : NULL;
    if (!desc || !responds(desc, "componentsSeparatedByString:")) return NULL;
    id parts = M1(desc, "componentsSeparatedByString:", nsstr("\n"));
    if (MCount(parts) < 5 || !strEq(MAt(parts, 0), "lcsg1")) return NULL;
    // A job that already reached a terminal state (failed after
    // retries, or handed to the host installer) was removed from
    // gDlJobs, but its taskDescription survives until didComplete.
    // Rebuilding it here resurrects the download (retry storm /
    // duplicate install). Dest paths are unique per job.
    if (gDlFinishedDests && responds(gDlFinishedDests, "containsObject:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(gDlFinishedDests,
            S("containsObject:"), MAt(parts, 1)))
        return NULL;
    // A retry replaced this job's task: the old task's late
    // didComplete must map back to the same job (its inner
    // handler then ignores the stale task), not spawn a dup.
    if (gDlJobs) {
        id jobs = M(gDlJobs, "allValues");
        for (NSUInteger i = 0; i < MCount(jobs); i++) {
            id job = MAt(jobs, i);
            id dest = dictGet(job, "dest");
            if (dest && responds(dest, "isEqualToString:") &&
                ((BOOL (*)(id, SEL, id))objc_msgSend)(dest,
                    S("isEqualToString:"), MAt(parts, 1)))
                return job;
        }
    }
    if (!gDlJobs) gDlJobs = retain(newDict());
    id job = newDict();
    id jid = dlNumI(gDlNextId++);
    dictSet(job, "id", jid);
    dictSet(job, "dest", MAt(parts, 1));
    dictSet(job, "workDir", MAt(parts, 2));
    dictSet(job, "name", MAt(parts, 3));
    dictSet(job, "bundle", MAt(parts, 4));
    dictSet(job, "task", task);
    // Line 6 = original source download URL, line 7 = version:
    // without them a background-relaunched job that then drops
    // has no link left to resume from and just fails.
    if (MCount(parts) > 5 && strLen(MAt(parts, 5)) > 0) {
        id u = M1(CLS("NSURL"), "URLWithString:", MAt(parts, 5));
        if (u) { id c = newArray(); arrAdd(c, u); dictSet(job, "candidates", c); }
    }
    if (MCount(parts) > 6) dictSet(job, "version", MAt(parts, 6));
    dictSet(job, "busy", dlNumI(1));
    dictSet(job, "stage", dlNumI(0));
    dictSet(job, "lastPct", dlNumI(-1));
    dictSet(job, "expected", dlNumLL(-1));
    ((void (*)(id, SEL, id, id))objc_msgSend)(gDlJobs,
        S("setObject:forKey:"), job, jid);
    return job;
}
static id dlJobForId(id jid) {
    return (jid && gDlJobs) ? M1(gDlJobs, "objectForKey:", jid) : NULL;
}
static void dlRemoveCurrent(void) {
    if (gDlCurrent) {
        id dest = dictGet(gDlCurrent, "dest");
        if (dest) {
            if (!gDlFinishedDests) {
                id cls = CLS("NSMutableSet");
                gDlFinishedDests = cls ? retain(M(cls, "new")) : NULL;
            }
            if (gDlFinishedDests && responds(gDlFinishedDests, "addObject:"))
                MV1(gDlFinishedDests, "addObject:", dest);
        }
    }
    if (gDlCurrent && gDlJobs) {
        id jid = dictGet(gDlCurrent, "id");
        if (jid && responds(gDlJobs, "removeObjectForKey:"))
            MV1(gDlJobs, "removeObjectForKey:", jid);
    }
    gDlCurrent = NULL;
    if (dlActiveCount() == 0 && gDlToastText) {
        MV(gDlToastText, "release"); gDlToastText = NULL;
    }
}
static void dlShowProgress(id msg) {
    if (msg && gDlToastText && responds(msg, "isEqualToString:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(msg,
            S("isEqualToString:"), gDlToastText))
        return;
    if (gDlToastText) MV(gDlToastText, "release");
    gDlToastText = retain(msg);
    showToast(msg);
}
static void dlReshowProgress(void) {
    if (gDlToastText && dlActiveCount() > 0) showToast(gDlToastText);
}
static id dlSharedSession(void) {
    if (gDlSession) return gDlSession;
    if (!gHelper) return NULL;
    id cfgCls = CLS("NSURLSessionConfiguration");
    id cfg = NULL;
    if (cfgCls && responds(cfgCls, "backgroundSessionConfigurationWithIdentifier:"))
        cfg = M1(cfgCls, "backgroundSessionConfigurationWithIdentifier:",
                 nsstr("com.lcsg.source-downloads"));
    if (!cfg && cfgCls) cfg = M(cfgCls, "defaultSessionConfiguration");
    if (!cfg) return NULL;
    // Background session: system keeps downloading while the
    // host is backgrounded/locked; not discretionary, launch
    // events on so completion is delivered after relaunch.
    if (responds(cfg, "setDiscretionary:")) MVB(cfg, "setDiscretionary:", NO);
    if (responds(cfg, "setSessionSendsLaunchEvents:"))
        MVB(cfg, "setSessionSendsLaunchEvents:", YES);
    if (responds(cfg, "setHTTPMaximumConnectionsPerHost:"))
        MVL(cfg, "setHTTPMaximumConnectionsPerHost:", 6);
    if (responds(cfg, "setTimeoutIntervalForResource:"))
        MVD(cfg, "setTimeoutIntervalForResource:", 86400.0);
    if (responds(cfg, "setTimeoutIntervalForRequest:"))
        MVD(cfg, "setTimeoutIntervalForRequest:", 300.0);
    // Speed: background sessions are system-scheduled and get
    // throttled (waitsForConnectivity, expensive/constrained
    // network gates, discretionary deferral). Open every gate
    // so foreground speed matches a plain download while the
    // background session still survives backgrounding/locking.
    // waitsForConnectivity must stay YES: with NO a transient
    // drop (background network switch, lock-screen radio sleep,
    // slow server stall) FAILS the task outright instead of the
    // system pausing and resuming it when connectivity returns.
    // That was the background-disconnect bug. It does not slow
    // downloads while online; it only waits instead of failing.
    if (responds(cfg, "setWaitsForConnectivity:"))
        MVB(cfg, "setWaitsForConnectivity:", YES);
    if (responds(cfg, "setAllowsCellularAccess:"))
        MVB(cfg, "setAllowsCellularAccess:", YES);
    if (responds(cfg, "setAllowsExpensiveNetworkAccess:"))
        MVB(cfg, "setAllowsExpensiveNetworkAccess:", YES);
    if (responds(cfg, "setAllowsConstrainedNetworkAccess:"))
        MVB(cfg, "setAllowsConstrainedNetworkAccess:", YES);
    if (responds(cfg, "setMultipathServiceType:"))
        MVL(cfg, "setMultipathServiceType:", 1); // handover
    id sesCls = CLS("NSURLSession");
    id queue = M(CLS("NSOperationQueue"), "mainQueue");
    id session = (sesCls && responds(sesCls, "sessionWithConfiguration:delegate:delegateQueue:"))
        ? ((id (*)(id, SEL, id, id, id))objc_msgSend)(sesCls,
            S("sessionWithConfiguration:delegate:delegateQueue:"),
            cfg, gHelper, queue) : NULL;
    gDlSession = retain(session);
    return gDlSession;
}
static id appendStr(id a, id b) {
    if (!a) return b ? b : nsstr("");
    return M1(a, "stringByAppendingString:", b ? b : nsstr(""));
}
static id llString(long long n) {
    id c = CLS("NSNumber");
    if (c && responds(c, "numberWithLongLong:"))
        return M(((id (*)(id, SEL, long long))objc_msgSend)(
            c, S("numberWithLongLong:"), n), "description");
    return nsstr("0");
}
// Unique candidate hosts, shown in download-failure alerts so a
// 404 can be pinned to the exact link origin from a screenshot.
static id candidateHostsString(void) {
    id out = NULL;
    for (NSUInteger i = 0; i < MCount(gSelfCandidates); i++) {
        id host = M(MAt(gSelfCandidates, i), "host");
        if (!host || strLen(host) == 0) host = nsstr("-");
        BOOL dup = NO;
        if (out && responds(out, "containsString:")) {
            id mid = M1(M1(nsstr(", "), "stringByAppendingString:", host),
                        "stringByAppendingString:", nsstr(","));
            id tail = M1(nsstr(", "), "stringByAppendingString:", host);
            dup = strEq(out, utf8Of(host) ? utf8Of(host) : "") ||
                  ((BOOL (*)(id, SEL, id))objc_msgSend)(
                      out, S("containsString:"), mid) ||
                  hasSuffix(out, utf8Of(tail) ? utf8Of(tail) : "");
        }
        if (dup) continue;
        out = out ? appendStr(appendStr(out, nsstr(", ")), host) : host;
    }
    return out ? out : nsstr("-");
}
// Full first candidate link, shown in download-failure alerts
// so the exact 404 URL can be read off a screenshot.
static id fmgr(void) { return M(CLS("NSFileManager"), "defaultManager"); }
static BOOL makeDir(id path) {
    id fm = fmgr();
    return fm && path && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:") &&
        ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(fm,
            S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
            path, YES, NULL, NULL);
}
static BOOL movePathErr(id from, id to, id *errOut) {
    id fm = fmgr(); id err = NULL;
    BOOL ok = fm && from && to && responds(fm, "moveItemAtPath:toPath:error:") &&
        ((BOOL (*)(id, SEL, id, id, id *))objc_msgSend)(fm,
            S("moveItemAtPath:toPath:error:"), from, to, &err);
    if (!ok && errOut)
        *errOut = err ? asString(M(err, "localizedDescription")) : NULL;
    return ok;
}
static BOOL movePath(id from, id to) { return movePathErr(from, to, NULL); }
static BOOL copyPath(id from, id to) {
    id fm = fmgr();
    return fm && from && to && responds(fm, "copyItemAtPath:toPath:error:") &&
        ((BOOL (*)(id, SEL, id, id, id *))objc_msgSend)(fm,
            S("copyItemAtPath:toPath:error:"), from, to, NULL);
}
static void removePath(id path) {
    id fm = fmgr();
    if (fm && path && responds(fm, "removeItemAtPath:error:"))
        ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("removeItemAtPath:error:"), path, NULL);
}
static long long fileSizeOf(id path) {
    id fm = fmgr();
    id attrs = (fm && path && responds(fm, "attributesOfItemAtPath:error:"))
        ? ((id (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("attributesOfItemAtPath:error:"), path, NULL) : NULL;
    id size = dictGet(attrs, "NSFileSize");
    return (size && responds(size, "longLongValue"))
        ? ((long long (*)(id, SEL))objc_msgSend)(size, S("longLongValue")) : 0;
}
static id plistDictAt(id path) {
    id c = CLS("NSDictionary");
    id d = (c && path && fileExists(path) &&
            responds(c, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(c,
            S("dictionaryWithContentsOfFile:"), path) : NULL;
    return isKind(d, "NSDictionary") ? d : NULL;
}
static id sanitizeStem(id bundle) {
    const char *s = utf8Of(bundle);
    if (!s || !s[0]) return nsstr("App");
    char buf[256]; int n = 0;
    for (int i = 0; s[i] && n < 200; i++) {
        char c = s[i];
        BOOL ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        buf[n++] = ok ? c : '_';
    }
    buf[n] = 0;
    while (n > 0 && buf[0] == '.') { // never a hidden/traversal stem
        for (int i = 0; i < n; i++) buf[i] = buf[i + 1];
        n--;
    }
    return n ? nsstr(buf) : nsstr("App");
}
static id appGroupPathCached(void) {
    id utils = CLS("LCSharedUtils");
    id p = utils ? asString(M(utils, "appGroupPath")) : NULL;
    if (p) return p;
    id fm = fmgr();
    id gid = utils ? asString(M(utils, "appGroupID")) : NULL;
    if (!gid) gid = nsstr("group.com.SideStore.SideStore");
    if (fm && responds(fm, "containerURLForSecurityApplicationGroupIdentifier:"))
        return asString(M(M1(fm,
            "containerURLForSecurityApplicationGroupIdentifier:", gid), "path"));
    return NULL;
}
static id candidateAppDirs(void) {
    id dirs = newArray();
    id docs = documentsPath();
    arrAdd(dirs, pathJoin(docs, "Applications"));
    arrAdd(dirs, pathJoin(pathJoin(docs, "LiveContainer"), "Applications"));
    id group = appGroupPathCached();
    if (group) {
        arrAdd(dirs, pathJoin(pathJoin(group, "LiveContainer"), "Applications"));
        arrAdd(dirs, pathJoin(group, "Applications"));
    }
    return dirs;
}
static BOOL idMatches(id cand, id bundle, BOOL *exactOut) {
    if (exactOut) *exactOut = NO;
    const char *a = utf8Of(cand), *b = utf8Of(bundle);
    if (!a || !b || !a[0] || !b[0]) return NO;
    // case-insensitive compare / dotted-prefix relationship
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
// Find the installed bundle for this record so the update replaces
// it in place (same folder = same data containers/settings).
static id findExistingApp(id bundle, id name, id *oldInfoOut, id *versionOut) {
    if (oldInfoOut) *oldInfoOut = NULL;
    if (versionOut) *versionOut = NULL;
    id dirs = candidateAppDirs();
    id best = NULL, bestInfo = NULL, bestVer = NULL;
    int bestScore = 0;
    for (NSUInteger d = 0; d < MCount(dirs); d++) {
        id dir = MAt(dirs, d);
        id entries = dirEntries(dir);
        for (NSUInteger i = 0; i < MCount(entries); i++) {
            id e = MAt(entries, i);
            id appPath = M1(dir, "stringByAppendingPathComponent:", e);
            id info = plistDictAt(pathJoin(appPath, "Info.plist"));
            id lc = plistDictAt(pathJoin(appPath, "LCAppInfo.plist"));
            if (!info && !lc) continue;
            int score = 0; BOOL exact = NO;
            id ids[5] = {dictGet(lc, "LCOrignalBundleIdentifier"),
                         dictGet(lc, "LCOriginalBundleIdentifier"),
                         dictGet(lc, "LCBundleIdentifier"),
                         dictGet(info, "CFBundleIdentifier"),
                         dictGet(lc, "CFBundleIdentifier")};
            for (int k = 0; k < 5; k++) {
                if (idMatches(asString(ids[k]), bundle, &exact))
                    score = exact ? 100 : (score < 60 ? 60 : score);
            }
            id stem = responds(e, "stringByDeletingPathExtension")
                ? M(e, "stringByDeletingPathExtension") : e;
            if (idMatches(stem, bundle, &exact) && score < 40) score = 40;
            id disp = asString(dictGet(info, "CFBundleDisplayName"));
            if (!disp) disp = asString(dictGet(info, "CFBundleName"));
            if (disp && name && strEq(disp, utf8Of(name) ? utf8Of(name) : "") &&
                score < 20) score = 20;
            if (score > bestScore) {
                bestScore = score; best = appPath; bestInfo = lc;
                bestVer = asString(dictGet(info, "CFBundleShortVersionString"));
                if (!bestVer) bestVer = asString(dictGet(info, "CFBundleVersion"));
            }
        }
    }
    if (oldInfoOut) *oldInfoOut = bestInfo;
    if (versionOut) *versionOut = bestVer;
    return bestScore > 0 ? best : NULL;
}
static BOOL hostClassNameOK(const char *name) {
    if (!name) return NO;
    if (containsCI(name, "LCSourcesGrid") || containsCI(name, "LCSimpleGrid") ||
        containsCI(name, "LCGridAll") || containsCI(name, "LCSV"))
        return NO;
    return containsCI(name, "LiveContainer") || containsCI(name, "AppLaunch") ||
           containsCI(name, "SideStore") || containsCI(name, "AltStore") ||
           containsCI(name, "Installer") || containsCI(name, "Coordinator") ||
           strstr(name, "LC") != NULL;
}
static const char *kInstallURLSels[] = {
    "installIpaFile:", "installIPAFile:", "installIPA:", "installAppAtURL:",
    "installAppWithURL:", "installFromURL:", "installFromUrl:",
    "startInstallApp:", "installLocalIpa:", "installLocalIPA:",
    "handleInstallURL:", "installAppFromURL:", NULL};
static const char *kInstallPathSels[] = {
    "installAppAtPath:", "installIpaAtPath:", "installIPAAtPath:",
    "installFromPath:", NULL};
static BOOL noteDirectCandidate(id target, const char *sel, NSInteger kind,
                                const char *clsName) {
    if (gDirectTarget || !target || !sel) return NO;
    gDirectTarget = retain(target);
    gDirectSelector = retain(nsstr(sel));
    gDirectClassName = retain(nsstr(clsName ? clsName : "?"));
    gDirectArgKind = kind;
    return YES;
}
static void scanVCForInstaller(id vc, int depth) {
    if (!vc || depth > 10 || gDirectTarget) return;
    const char *name = class_getName(object_getClass(vc));
    if (hostClassNameOK(name)) {
        for (int i = 0; kInstallURLSels[i] && !gDirectTarget; i++)
            if (responds(vc, kInstallURLSels[i]))
                noteDirectCandidate(vc, kInstallURLSels[i], 1, name);
        for (int i = 0; kInstallPathSels[i] && !gDirectTarget; i++)
            if (responds(vc, kInstallPathSels[i]))
                noteDirectCandidate(vc, kInstallPathSels[i], 2, name);
    }
    id stack = M(vc, "viewControllers");
    for (NSUInteger i = 0; i < MCount(stack) && !gDirectTarget; i++)
        scanVCForInstaller(MAt(stack, i), depth + 1);
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children) && !gDirectTarget; i++)
        scanVCForInstaller(MAt(children, i), depth + 1);
    id presented = M(vc, "presentedViewController");
    if (presented) scanVCForInstaller(presented, depth + 1);
}
// Enumerate registered host classes for install interfaces and
// build the diagnostic string shown on failure.
static void enumerateHostInstallers(void) {
    // Cache: scanning every registered class on every update made
    // invoking the host installer feel slow. Host install entry
    // does not change between updates in one process.
    if (gHostEnumerated && (gDirectTarget || gHostNotifyEvidence))
        return;
    if (gDirectTarget) { MV(gDirectTarget, "release"); gDirectTarget = NULL; }
    if (gDirectSelector) { MV(gDirectSelector, "release"); gDirectSelector = NULL; }
    if (gDirectClassName) { MV(gDirectClassName, "release"); gDirectClassName = NULL; }
    gDirectArgKind = 0;
    gHostExtract = dlsym((void *)-2, "extract") != NULL;
    id appInfoCls = CLS("LCAppInfo");
    gHostAppInfo = appInfoCls &&
        clsHasInstMethod(appInfoCls, "initWithBundlePath:") &&
        clsHasInstMethod(appInfoCls,
            "patchExecAndSignIfNeedWithCompletionHandler:progressHandler:forceSign:");
    id utilsCls = CLS("LCUtils");
    gHostSign = utilsCls &&
        clsHasClassMethod(utilsCls, "signAppBundleWithURL:completionHandler:");
    gHostNotifyEvidence = NO;
    scanVCForInstaller(rootVC(), 0);
    typedef Class *(*CopyClassListFn)(unsigned int *);
    CopyClassListFn copyList =
        (CopyClassListFn)dlsym((void *)-2, "objc_copyClassList");
    if (copyList) {
        unsigned int count = 0;
        Class *list = copyList(&count);
        const char *accessors[] = {"shared", "sharedInstance",
                                   "sharedManager", "defaultManager", NULL};
        for (unsigned int i = 0; list && i < count; i++) {
            Class c = list[i];
            const char *name = c ? class_getName(c) : NULL;
            if (!name) continue;
            if (containsCI(name, "LCAppListView") ||
                containsCI(name, "AppLaunchCoordinator") ||
                containsCI(name, "LiveContainerSwiftUI"))
                gHostNotifyEvidence = YES;
            if (gDirectTarget || !hostClassNameOK(name)) continue;
            // class-method install entry
            for (int s = 0; kInstallURLSels[s] && !gDirectTarget; s++)
                if (clsHasClassMethod((id)c, kInstallURLSels[s]))
                    noteDirectCandidate((id)c, kInstallURLSels[s], 1, name);
            for (int s = 0; kInstallPathSels[s] && !gDirectTarget; s++)
                if (clsHasClassMethod((id)c, kInstallPathSels[s]))
                    noteDirectCandidate((id)c, kInstallPathSels[s], 2, name);
            // singleton instance install entry (coordinator-like only)
            if (!gDirectTarget &&
                (containsCI(name, "Coordinator") || containsCI(name, "Installer") ||
                 containsCI(name, "AppLaunch") || containsCI(name, "SideStore") ||
                 containsCI(name, "AltStore"))) {
                BOOL hasInst = NO;
                for (int s = 0; kInstallURLSels[s]; s++)
                    if (clsHasInstMethod((id)c, kInstallURLSels[s])) hasInst = YES;
                for (int s = 0; kInstallPathSels[s]; s++)
                    if (clsHasInstMethod((id)c, kInstallPathSels[s])) hasInst = YES;
                if (hasInst) {
                    for (int a = 0; accessors[a] && !gDirectTarget; a++) {
                        if (!clsHasClassMethod((id)c, accessors[a])) continue;
                        id inst = ((id (*)(id, SEL))objc_msgSend)(
                            (id)c, S(accessors[a]));
                        if (!inst) continue;
                        for (int s = 0; kInstallURLSels[s] && !gDirectTarget; s++)
                            if (responds(inst, kInstallURLSels[s]))
                                noteDirectCandidate(inst, kInstallURLSels[s], 1, name);
                        for (int s = 0; kInstallPathSels[s] && !gDirectTarget; s++)
                            if (responds(inst, kInstallPathSels[s]))
                                noteDirectCandidate(inst, kInstallPathSels[s], 2, name);
                    }
                }
            }
        }
        if (list) {
            typedef void (*FreeFn)(void *);
            FreeFn freeFn = (FreeFn)dlsym((void *)-2, "free");
            if (freeFn) freeFn(list);
        }
    }
    id diag = nsstr("host: extract:");
    diag = appendStr(diag, gHostExtract ? nsstr("1") : nsstr("0"));
    diag = appendStr(diag, nsstr(" LCAppInfo:"));
    diag = appendStr(diag, gHostAppInfo ? nsstr("1") : nsstr("0"));
    diag = appendStr(diag, nsstr(" sign:"));
    diag = appendStr(diag, gHostSign ? nsstr("1") : nsstr("0"));
    diag = appendStr(diag, nsstr(" direct:"));
    if (gDirectTarget) {
        diag = appendStr(diag, gDirectClassName);
        diag = appendStr(diag, nsstr("."));
        diag = appendStr(diag, gDirectSelector);
    } else diag = appendStr(diag, nsstr("-"));
    diag = appendStr(diag, nsstr(" notify:"));
    diag = appendStr(diag, gHostNotifyEvidence ? nsstr("1") : nsstr("0"));
    diag = appendStr(diag, nsstr("\n"));
    diag = appendStr(diag, gSourceLoadDiag ? gSourceLoadDiag : nsstr("dl:-"));
    if (gSelfDiag) MV(gSelfDiag, "release");
    gSelfDiag = retain(diag);
    gHostEnumerated = YES;
}
static void selfCleanup(BOOL keepIPA) {
    if (gSelfPollTimer) {
        MV(gSelfPollTimer, "invalidate"); MV(gSelfPollTimer, "release");
        gSelfPollTimer = NULL;
    }
    // Shared background session: never invalidate it here, other
    // downloads (and background continuation) depend on it.
    if (gSelfSession) { MV(gSelfSession, "release"); gSelfSession = NULL; }
    if (gSelfTask) { MV(gSelfTask, "release"); gSelfTask = NULL; }
    if (gSelfCandidates) {
        MV(gSelfCandidates, "release"); gSelfCandidates = NULL;
    }
    gSelfCandidateIndex = 0;
    gSelfResumeOffset = 0; gSelfExpectedBytes = -1;
    gSelfResumeDataUsed = NO; gSelfRetryPending = NO;
    if (gSelfBgTask) { bgTaskEnd(gSelfBgTask); gSelfBgTask = 0; }
    if (gSelfResumeData) { MV(gSelfResumeData, "release"); gSelfResumeData = NULL; }
    if (!keepIPA && gSelfWorkDir) removePath(gSelfWorkDir);
    gAwaitingInstallChoice = NO;
    gSelfBusy = NO;
    dlRemoveCurrent(); // this job done; others keep downloading
}
static void selfFail(id reason) {
    // Reason FIRST and complete; diagnostics short below it so
    // the alert never scrolls the reason off the top (the old
    // hosts/link/host/dl/full-IPA-path message did exactly that).
    id msg = reason ? reason : nsstr("");
    if (gSelfPrimaryReason && strLen(gSelfPrimaryReason) > 0 &&
        !(responds(msg, "containsString:") &&
          ((BOOL (*)(id, SEL, id))objc_msgSend)(msg,
              S("containsString:"), gSelfPrimaryReason))) {
        msg = appendStr(appendStr(msg, nsstr("\n")), gSelfPrimaryReason);
    }
    if (gSelfDiag) {
        // first diag line only (host: ...), drop dl: line
        id diag = gSelfDiag;
        const char *du = utf8Of(diag);
        if (du) {
            const char *nl = NULL;
            for (const char *q = du; *q; q++) if (*q == '\n') { nl = q; break; }
            if (nl) {
                char buf[160]; long n = nl - du;
                if (n > 150) n = 150;
                memcpy(buf, du, n); buf[n] = 0;
                diag = nsstr(buf);
            }
        }
        msg = appendStr(appendStr(msg, nsstr("\n")), diag);
    }
    if (gSelfDestPath && fileExists(gSelfDestPath))
        msg = appendStr(msg, nsstr("\nIPA \xe5\xb7\xb2\xe4\xbf\x9d\xe7\x95\x99\xe5\x9c\xa8\xe4\xb8\xb4\xe6\x97\xb6\xe7\x9b\xae\xe5\xbd\x95\xe3\x80\x82"));
        // IPA 已保留在临时目录。
    selfCleanup(YES);
    showToast(nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xa4\xb1\xe8\xb4\xa5")); // 更新失败
    showInstallAlert(msg);
}
static void notifyAppInstalled(void) {
    // App-page grid rescans and syncs the host's in-memory app
    // list; without it a newly installed app shows as a card but
    // tapping it errors "app not found" until the host restarts
    // (host only loads its app list at launch / own installs).
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (center && responds(center, "postNotificationName:object:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(center,
            S("postNotificationName:object:"),
            nsstr("LCSimpleGridAppInstalledNotification"), NULL);
}
static void selfSucceed(void) {
    id name = gSelfName ? gSelfName : nsstr("");
    selfCleanup(NO);
    notifyAppInstalled();
    silentFinish(appendStr(
        nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x9a"), name));
    // 更新完成：
}
static void helperSelfPoll(id self, SEL cmd, id timer);
static void helperSelfPoll(id self, SEL cmd, id timer) {
    (void)self; (void)cmd; (void)timer;
    if (!gSelfBusy) return;
    if (gSelfStage == 1) { // unpack/sign: version flips before signing ends
        if (nowSeconds() - gSelfStart > 900)
            selfFail(nsstr("\xe5\xae\x89\xe8\xa3\x85\xe8\xb6\x85\xe6\x97\xb6\xef\bc\x9a\xe5\xae\xbf\xe4\xb8\xbb\xe7\xad\xbe\xe5\x90\x8d\xe6\x9c\xaa\xe5\x9b\x9e\xe8\xb0\x83\xe3\x80\x82"));
            // 安装超时：宿主签名未回调。
        return;
    }
    if (gSelfStage != 2) return;
    id ver = NULL;
    findExistingApp(gSelfBundle, gSelfName, NULL, &ver);
    BOOL updated = NO;
    if (ver && gSelfVersion && strLen(gSelfVersion) > 0)
        updated = compareVersionBuild(ver, NULL, gSelfVersion, NULL) >= 0;
    else if (ver && gSelfInitialVersion)
        updated = compareVersionBuild(ver, NULL, gSelfInitialVersion, NULL) > 0;
    if (updated) { selfSucceed(); return; }
    if (nowSeconds() - gSelfStart > 300) {
        selfFail(nsstr("\xe5\xae\xbf\xe4\xb8\xbb\xe5\xae\x89\xe8\xa3\x85\xe6\x8e\xa5\xe5\x8f\xa3\xe6\x9c\xaa\xe7\xa1\xae\xe8\xae\xa4\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x88\xe6\x97\xa0\xe7\x9b\xb4\xe6\x8e\xa5\xe5\xae\x89\xe8\xa3\x85\xe6\x96\xb9\xe6\xb3\x95\x2f\xe9\x80\x9a\xe7\x9f\xa5\xe7\x9b\x91\xe5\x90\xac\xe8\x80\x85\xe6\x88\x96\xe5\xae\x89\xe8\xa3\x85\xe6\x9c\xaa\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x89\xe3\x80\x82"));
        // 宿主安装接口未确认完成（无直接安装方法/通知监听者或安装未完成）。
    }
}

static id topVisibleVC(void) {
    id root = rootVC();
    if (!root) return NULL;
    id tbc = findTabBarController(root, 0);
    id vc = root;
    if (tbc) {
        id sel = M(tbc, "selectedViewController");
        id top = sel ? M(sel, "topViewController") : NULL;
        vc = top ? top : (sel ? sel : tbc);
    }
    for (int i = 0; vc && i < 8; i++) {
        id presented = M(vc, "presentedViewController");
        if (!presented) break;
        if (isKind(presented, "UIAlertController")) break;
        vc = presented;
    }
    return vc;
}
static BOOL chainHasAlert(id vc) {
    for (int i = 0; vc && i < 10; i++) {
        if (isKind(vc, "UIAlertController")) return YES;
        vc = M(vc, "presentedViewController");
    }
    return NO;
}
static id appTabVC(void) {
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    id vcs = tbc ? M(tbc, "viewControllers") : NULL;
    for (NSUInteger i = 0; i < MCount(vcs); i++) {
        id vc = MAt(vcs, i);
        id item = vc ? M(vc, "tabBarItem") : NULL;
        id title = item ? M(item, "title") : NULL;
        if (strEq(title, "App")) return vc;
    }
    return MCount(vcs) > 1 ? MAt(vcs, 1) : NULL;
}
// The host install alert is presented by the SwiftUI hosting VC
// nested inside the App tab's nav stack, so walking only the
// presented chain from the tab VC never sees it. Walk children
// and presented VCs (bounded) instead.
static BOOL presentedAlertInTree(id vc, int depth) {
    if (!vc || depth > 8) return NO;
    if (isKind(vc, "UIAlertController")) return YES;
    id presented = M(vc, "presentedViewController");
    if (presented && presentedAlertInTree(presented, depth + 1))
        return YES;
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++)
        if (presentedAlertInTree(MAt(children, i), depth + 1))
            return YES;
    return NO;
}
static BOOL isInAppTabSubtree(id vc) {
    id appVC = appTabVC();
    if (!vc || !appVC) return NO;
    for (int i = 0; vc && i < 10; i++) {
        if (vc == appVC) return YES;
        vc = M(vc, "parentViewController");
    }
    return NO;
}
static void hostAnchorRestore(BOOL removeFromHost) {
    (void)removeFromHost;
    if (!gHostAnchorView) return;
    id v = gHostAnchorView;
    id vc = gHostAnchorVC;
    // If the tab controller already took the view back (user
    // switched to the App tab) it is legitimately visible there:
    // restore alpha/interaction only, never send disappearance.
    BOOL tabTookIt = M(v, "window") &&
        M(v, "superview") != gHostAnchorHost;
    BOOL sendDisappear = gHostAnchorAppeared && vc && !tabTookIt &&
        responds(vc, "beginAppearanceTransition:animated:") &&
        responds(vc, "endAppearanceTransition");
    if (sendDisappear)
        ((void (*)(id, SEL, BOOL, BOOL))objc_msgSend)(vc,
            S("beginAppearanceTransition:animated:"), NO, NO);
    if (responds(v, "setAlpha:"))
        ((void (*)(id, SEL, double))objc_msgSend)(v, S("setAlpha:"),
            gHostAnchorOrigAlpha);
    MVB(v, "setUserInteractionEnabled:", gHostAnchorOrigInteract);
    if (gHostAnchorHost && M(v, "superview") == gHostAnchorHost) {
        // Still anchored in the source view: put the App view
        // back exactly where it came from, whichever tab the
        // user is on now. Leaving it in the source view with
        // alpha restored showed the App list through the
        // translucent source overlay on return, and removing
        // it parentless (when it had a superview) made the
        // App tab blank/grey until re-added.
        MV(v, "removeFromSuperview");
        MVRect(v, "setFrame:", gHostAnchorOrigFrame);
        MVL(v, "setAutoresizingMask:", gHostAnchorOrigAutoresizing);
        id origSuper = gHostAnchorOrigSuperview;
        if (origSuper && origSuper != gHostAnchorHost) {
            if (gHostAnchorOrigIndex >= 0 &&
                responds(origSuper, "insertSubview:atIndex:"))
                ((void (*)(id, SEL, id, NSInteger))objc_msgSend)(
                    origSuper, S("insertSubview:atIndex:"), v,
                    gHostAnchorOrigIndex);
            else
                MV1(origSuper, "addSubview:", v);
        }
    }
    if (sendDisappear) MV(vc, "endAppearanceTransition");
    MV(v, "release");
    if (vc) MV(vc, "release");
    gHostAnchorView = NULL;
    gHostAnchorHost = NULL;
    gHostAnchorVC = NULL;
    gHostAnchorAppeared = NO;
    gHostAnchorOrigSuperview = NULL;
    gHostAnchorOrigIndex = -1;
}
static void hostAnchorInsert(void) {
    if (gHostAnchorView) return;
    id appVC = appTabVC();
    id top = appVC ? M(appVC, "topViewController") : NULL;
    id v = M(top ? top : appVC, "view");
    id host = hostView();
    if (!v || !host || v == host || M(v, "window")) return;
    if (!M(host, "window")) return; // anchor must land on-window
    if (M(v, "superview") == host) return;
    gHostAnchorOrigAlpha = responds(v, "alpha")
        ? ((double (*)(id, SEL))objc_msgSend)(v, S("alpha")) : 1;
    gHostAnchorOrigInteract = MB(v, "isUserInteractionEnabled");
    gHostAnchorOrigSuperview = M(v, "superview");
    gHostAnchorOrigFrame = MRect(v, "frame");
    gHostAnchorOrigAutoresizing = responds(v, "autoresizingMask")
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(v, S("autoresizingMask")) : 0;
    gHostAnchorOrigIndex = -1;
    if (gHostAnchorOrigSuperview) {
        id subs = M(gHostAnchorOrigSuperview, "subviews");
        for (NSUInteger i = 0; i < MCount(subs); i++)
            if (MAt(subs, i) == v) { gHostAnchorOrigIndex = (NSInteger)i; break; }
    }
    gHostAnchorView = retain(v);
    gHostAnchorHost = host;
    gHostAnchorVC = retain(top ? top : appVC);
    gHostAnchorAppeared = NO;
    CGRect b = MRect(host, "bounds");
    MVRect(v, "setFrame:", b);
    MVL(v, "setAutoresizingMask:", 18);
    if (responds(v, "setAlpha:"))
        ((void (*)(id, SEL, double))objc_msgSend)(v, S("setAlpha:"), 0.01);
    MVB(v, "setUserInteractionEnabled:", NO);
    if (responds(host, "insertSubview:atIndex:"))
        ((void (*)(id, SEL, id, NSInteger))objc_msgSend)(host,
            S("insertSubview:atIndex:"), v, 0);
    else
        MV1(host, "addSubview:", v);
    // Keep the source grid above the anchored App view.
    if (gOverlay && M(gOverlay, "superview") == host)
        MV1(host, "bringSubviewToFront:", gOverlay);
    // Reparenting the view alone never made the host's SwiftUI
    // App view "appear": its onReceive/alert state stayed
    // deferred until the user visited the App tab, which is
    // exactly the reported bug. Send the appearance transition
    // so SwiftUI activates before the install notification is
    // posted (anchor is inserted pre-post in trigger below).
    id vc = gHostAnchorVC;
    if (vc && responds(vc, "beginAppearanceTransition:animated:") &&
        responds(vc, "endAppearanceTransition")) {
        gHostAnchorAppeared = YES;
        ((void (*)(id, SEL, BOOL, BOOL))objc_msgSend)(vc,
            S("beginAppearanceTransition:animated:"), YES, NO);
        MV(vc, "endAppearanceTransition");
    }
}
static void helperHostAlertWatch(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    double now = nowSeconds();
    if (pageState() != 1) {
        // User moved to another tab: restore the anchor (the
        // restore itself skips disappearance if the tab
        // controller already took the App view back).
        hostAnchorRestore(NO);
        gHostAlertPendingUntil = 0;
        return;
    }
    BOOL alert = presentedAlertInTree(appTabVC(), 0) ||
                 chainHasAlert(rootVC()) ||
                 chainHasAlert(topVisibleVC());
    if (now > gHostAlertPendingUntil) {
        // Never tear the anchor down under a live host alert;
        // wait for it to be dismissed first.
        if (!alert) { hostAnchorRestore(YES); return; }
        gHostAlertPendingUntil = now + 30;
    }
    if (alert) gHostAlertSaw = YES;
    if (gHostAlertSaw && !alert) {
        // Choice made/dismissed. Keep the anchor + redirect
        // window a little longer so a follow-up host install
        // sheet also lands on the source page instead of
        // deferring to the App tab; quiet expiry restores.
        gHostAlertSaw = NO;
        if (gHostAlertPendingUntil > now + 30)
            gHostAlertPendingUntil = now + 30;
    }
    if (!alert && !gHostAnchorView &&
        now - gHostAlertStartedAt > 0.5)
        hostAnchorInsert(); // fallback if pre-post insert failed
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("hostAlertWatch:"), NULL, 0.5);
}
static void hostAlertWatchStart(void) {
    if (pageState() != 1) return;
    double now = nowSeconds();
    if (gHostAlertPendingUntil < now) gHostAlertSaw = NO;
    gHostAlertStartedAt = now;
    gHostAlertPendingUntil = now + 90;
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        // One watch chain only: stacked chains restored/inserted
        // the anchor against each other on multi-download.
        id cancelCls = CLS("NSObject");
        if (cancelCls && responds(cancelCls,
                "cancelPreviousPerformRequestsWithTarget:selector:object:"))
            ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(cancelCls,
                S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
                gHelper, S("hostAlertWatch:"), NULL);
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("hostAlertWatch:"), NULL, 0.5);
    }
}
static BOOL triggerHostInstallNow(void) {
    gSelfStage = 2; gSelfStart = nowSeconds();
    // Anchor BEFORE posting: the host's SwiftUI App view only
    // observes InstallAppNotification / presents its choice
    // alert while appeared. Anchoring seconds after the post
    // (old behavior) was too late -- the notification was
    // already missed/deferred until the user visited the App
    // page. Every host-install path funnels through here.
    if (pageState() == 1) {
        hostAlertWatchStart();
        hostAnchorInsert();
    }
    id fileURL = M1(CLS("NSURL"), "fileURLWithPath:", gSelfDestPath);
    // Upstream install entry: LCAppListView observes
    // InstallAppNotification, object {"url": URL}; file URLs are
    // installed locally by installFromUrl:. Posted even without
    // class evidence (harmless if nobody listens; poll decides).
    id center = M(CLS("NSNotificationCenter"), "defaultCenter");
    if (center && fileURL &&
        responds(center, "postNotificationName:object:")) {
        id obj = newDict();
        dictSet(obj, "url", fileURL);
        dictSet(obj, "fileURL", fileURL);
        dictSet(obj, "path", gSelfDestPath);
        if (gSelfBundle) dictSet(obj, "bundleID", gSelfBundle);
        ((void (*)(id, SEL, id, id))objc_msgSend)(center,
            S("postNotificationName:object:"),
            nsstr("InstallAppNotification"), obj);
        gSelfInstallTriggered = YES;
        showToast(appendStr(
            nsstr("\xe5\xb7\xb2\xe4\xba\xa4\xe7\xbb\x99\xe5\xae\xbf\xe4\xb8\xbb\xe5\xae\x89\xe8\xa3\x85\xef\xbc\x9a"),
            gSelfName)); // 已交给宿主安装：
        selfCleanup(YES); // keep IPA file for host; no poll wait
        return YES;
    }
    return NO;
}
// Global blocks (no captures; one update at a time) for the host
// signing callbacks -- this file links no block runtime helpers.
typedef struct { void *isa; int flags; int reserved; void *invoke;
                 void *descriptor; } LCBlock;
static struct { unsigned long reserved; unsigned long size; }
    gBlockDesc = {0, sizeof(LCBlock)};
static id makeGlobalBlock(void *invoke, LCBlock *storage) {
    storage->isa = dlsym((void *)-2, "_NSConcreteGlobalBlock");
    storage->flags = 1 << 28; // BLOCK_IS_GLOBAL
    storage->reserved = 0;
    storage->invoke = invoke;
    storage->descriptor = &gBlockDesc;
    return storage->isa ? (id)storage : NULL;
}
// Background-task bridges (fresh-link lookup, download retry)
// must carry an expiration handler that ends the task: with a
// NULL handler iOS terminates the host when the bridge expires
// (retry backoff reaches 60s, past the background allowance),
// losing every in-memory download job. One global handler ends
// every registered bridge; the work itself (performSelector /
// bg queue) simply resumes on foreground.
static id gBgTaskIds = NULL; // [NSNumber]
static LCBlock gBgExpireBlock;
static void bgTaskExpireInvoke(void *block) {
    (void)block;
    id app = M(CLS("UIApplication"), "sharedApplication");
    id ids = gBgTaskIds;
    gBgTaskIds = NULL;
    for (NSUInteger i = 0; i < MCount(ids); i++) {
        id n = MAt(ids, i);
        NSUInteger t = (n && responds(n, "integerValue"))
            ? (NSUInteger)((NSInteger (*)(id, SEL))objc_msgSend)(
                n, S("integerValue")) : 0;
        if (t && app && responds(app, "endBackgroundTask:"))
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                app, S("endBackgroundTask:"), t);
    }
    if (ids) MV(ids, "release");
}
static NSUInteger bgTaskBegin(id name) {
    id app = M(CLS("UIApplication"), "sharedApplication");
    if (!app || !responds(app, "beginBackgroundTaskWithName:expirationHandler:"))
        return 0;
    id handler = makeGlobalBlock((void *)bgTaskExpireInvoke, &gBgExpireBlock);
    NSUInteger bg = ((NSUInteger (*)(id, SEL, id, id))objc_msgSend)(
        app, S("beginBackgroundTaskWithName:expirationHandler:"),
        name, handler);
    if (!bg || bg == (NSUInteger)-1) return 0;
    if (!gBgTaskIds) gBgTaskIds = retain(newArray());
    id num = dlNumI((NSInteger)bg);
    if (num) arrAdd(gBgTaskIds, num);
    return bg;
}
static void bgTaskEnd(NSUInteger task) {
    if (!task) return;
    BOOL registered = NO;
    if (gBgTaskIds) {
        for (NSInteger i = (NSInteger)MCount(gBgTaskIds) - 1; i >= 0; i--) {
            id n = MAt(gBgTaskIds, (NSUInteger)i);
            if (n && responds(n, "integerValue") &&
                (NSUInteger)((NSInteger (*)(id, SEL))objc_msgSend)(
                    n, S("integerValue")) == task) {
                registered = YES;
                if (responds(gBgTaskIds, "removeObjectAtIndex:"))
                    ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                        gBgTaskIds, S("removeObjectAtIndex:"), (NSUInteger)i);
            }
        }
    }
    // Already ended by the expiration handler (registry cleared):
    // ending again is an invalid-task call.
    if (!registered && MCount(gBgTaskIds) == 0) return;
    id app = M(CLS("UIApplication"), "sharedApplication");
    if (app && responds(app, "endBackgroundTask:"))
        ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
            app, S("endBackgroundTask:"), task);
}
static void helperHostInstallNow(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    id job = dlJobForId(arg);
    if (arg && !job) return; // already finished/removed: never
                             // fall through to another job's state
    if (job) dlLoad(job);
    if (!gSelfBusy) return;
    // Stay on the current page: do NOT switch tabs and do NOT
    // hide the source grid overlay. Switching + hiding left
    // the source tab showing the native source page after the
    // host install alert (refresh was blocked while the alert
    // was presented, and no hook fired after dismissal).
    // The host installer still receives InstallAppNotification
    // and appends the model; its choice alert presents from
    // the host side without us jumping pages.
    if (gOverlay && gEnabled && !gNativeMode)
        MVB(gOverlay, "setHidden:", NO);
    hostAlertWatchStart();
    if (!triggerHostInstallNow())
        selfFail(nsstr("\xe6\x89\xbe\xe4\xb8\x8d\xe5\x88\xb0\xe5\xae\xbf\xe4\xb8\xbb\xe5\xae\x89\xe8\xa3\x85\xe7\xa8\x8b\xe5\xba\x8f\xe3\x80\x82"));
        // 找不到宿主安装程序。
    // Host appends the model itself; ask the App grid to rescan
    // a few times so the card/version catches up without restart.
    notifyAppInstalled();
    if (dlActiveCount() > 0) dlReshowProgress();
    // Restore/keep the source grid after the host alert cycle.
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("installGrid:"), NULL, 0.8);
}
static void beginSelfInstall(void) {
    // Download already finished and validated. Hand the IPA to
    // the host's own installer (InstallAppNotification) so the
    // host unzips, signs AND appends the app to its in-memory
    // list -- newly installed apps then launch immediately, no
    // force-quit needed. The host shows its original
    // replace/new choice; redirected onto the source page
    // by the presentation hook / anchor watch above.
    gSelfStage = 2;
    gSelfInstallTriggered = YES; // didComplete must not re-run
    gSelfStart = nowSeconds();
    // Downloads finish in parallel, but the host installer shows
    // one choice alert at a time: space install posts out so a
    // second finished download does not clobber the first alert.
    double now = nowSeconds();
    double at = gHostInstallNextAt > now ? gHostInstallNextAt : now + 0.5;
    gHostInstallNextAt = at + 12.0;
    double delay = at - now;
    id jid = gDlCurrent ? dictGet(gDlCurrent, "id") : NULL;
    dlSave();
    if (delay > 0.6) {
        id msg = appendStr(nsstr("下载完成，等待安装："), gSelfName);
        if (dlActiveCount() > 1) {
            msg = appendStr(msg, nsstr("（共"));
            msg = appendStr(msg, llString(dlActiveCount()));
            msg = appendStr(msg, nsstr("个任务）"));
        }
        dlShowProgress(msg);
    }
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("hostInstallNow:"), jid, delay);
    } else {
        helperHostInstallNow(NULL, NULL, jid);
    }
}
static void validateAndBeginInstall(void);
// NSURLSession download delegate (helper class methods).
static void helperDlWriteInner(id self, SEL cmd, id session, id task,
                          long long written, long long totalWritten,
                          long long totalExpected) {
    (void)self; (void)cmd; (void)session; (void)written;
    if (!task || task != gSelfTask) return; // stale pre-retry task
    if (!gSelfBusy || totalExpected <= 0) return;
    // totalExpected is this response's length; with a Range resume
    // the full size is offset + response length.
    gSelfExpectedBytes = gSelfResumeOffset + totalExpected;
    long long doneBytes = gSelfResumeOffset + totalWritten;
    NSInteger pct = (NSInteger)(doneBytes * 100 / gSelfExpectedBytes);
    if (pct == gSelfLastPct) return;
    // Delegate runs on the main queue; didWriteData can fire
    // very frequently and each toast rebuild steals main-thread
    // time. Cap UI updates to ~2/sec (100% always shows).
    static double lastToastAt = 0;
    double now = nowSeconds();
    if (pct < 100 && now - lastToastAt < 0.5) return;
    lastToastAt = now;
    gSelfLastPct = pct;
    id msg = nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe4\xb8\x8b\xe8\xbd\xbd"); // 正在下载
    if (dlActiveCount() > 1) {
        msg = appendStr(msg, llString(dlActiveCount()));
        msg = appendStr(msg, nsstr("个"));
    }
    msg = appendStr(msg, nsstr("\xef\xbc\x9a")); // ：
    msg = appendStr(msg, gSelfName);
    msg = appendStr(msg, nsstr(" "));
    msg = appendStr(msg, llString(pct));
    msg = appendStr(msg, nsstr("%"));
    dlShowProgress(msg);
}
static void helperDlWrite(id self, SEL cmd, id session, id task,
                          long long written, long long totalWritten,
                          long long totalExpected) {
    id job = dlJobForTask(task);
    if (!job) return;
    // dlJobForTask also matches by dest (relaunch/retry mapping);
    // only the job's CURRENT task may report progress.
    if (dictGet(job, "task") != task) return;
    dlLoad(job);
    helperDlWriteInner(self, cmd, session, task, written, totalWritten, totalExpected);
    dlSave();
}
static void helperDlFinishInner(id self, SEL cmd, id session, id task, id location) {
    (void)self; (void)cmd; (void)session;
    // A replaced (pre-retry) task finishing late must not move its
    // file over the retry's dest or trigger install early.
    if (!task || task != gSelfTask) return;
    id response = task ? M(task, "response") : NULL;
    NSInteger status = (response && responds(response, "statusCode"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(response, S("statusCode")) : 0;
    gSelfHTTPStatus = status;
    if (status >= 300 && status < 400) {
        // Redirect was NOT followed (body is a tiny HTML stub,
        // which used to surface as "not an IPA"). Capture the
        // Location and follow it manually in didComplete.
        id headers = (response && responds(response, "allHeaderFields"))
            ? M(response, "allHeaderFields") : NULL;
        id loc = dictGet(headers, "Location");
        if (!loc) loc = dictGet(headers, "location");
        id locStr = asString(loc);
        id base = task ? M(task, "currentRequest") : NULL;
        id baseURL = base ? M(base, "URL") : NULL;
        id rurl = NULL;
        if (locStr && baseURL && responds(CLS("NSURL"), "URLWithString:relativeToURL:"))
            rurl = ((id (*)(id, SEL, id, id))objc_msgSend)(CLS("NSURL"),
                S("URLWithString:relativeToURL:"), locStr, baseURL);
        if (!rurl && locStr) rurl = M1(CLS("NSURL"), "URLWithString:", locStr);
        if (gSelfRedirectURL) MV(gSelfRedirectURL, "release");
        gSelfRedirectURL = retain(rurl);
        if (gSelfError) MV(gSelfError, "release");
        gSelfError = retain(appendStr(nsstr("HTTP "), llString(status)));
        return;
    }
    if (status >= 400) {
        if (gSelfError) MV(gSelfError, "release");
        gSelfError = retain(appendStr(nsstr("HTTP "), llString(status)));
        return;
    }
    // Content-Length verification data: expectedContentLength,
    // falling back to the Content-Length / Content-Range headers.
    if (response && responds(response, "expectedContentLength")) {
        long long exp = ((long long (*)(id, SEL))objc_msgSend)(
            response, S("expectedContentLength"));
        if (exp > 0) gSelfExpectedBytes = gSelfResumeOffset + exp;
    }
    id hdrs = (response && responds(response, "allHeaderFields"))
        ? M(response, "allHeaderFields") : NULL;
    id crange = asString(dictGet(hdrs, "Content-Range"));
    if (!crange) crange = asString(dictGet(hdrs, "content-range"));
    if (crange) { // bytes start-end/total
        const char *cs = utf8Of(crange);
        const char *slash = NULL;
        if (cs) for (const char *q = cs; *q; q++) if (*q == '/') slash = q;
        if (slash && slash[1] >= '0' && slash[1] <= '9') {
            long long tot = 0;
            for (const char *q = slash + 1; *q >= '0' && *q <= '9'; q++)
                tot = tot * 10 + (*q - '0');
            if (tot > 0) gSelfExpectedBytes = tot;
        }
    } else if (gSelfExpectedBytes <= 0) {
        id clen = asString(dictGet(hdrs, "Content-Length"));
        if (!clen) clen = asString(dictGet(hdrs, "content-length"));
        const char *cs = clen ? utf8Of(clen) : NULL;
        if (cs && *cs >= '0' && *cs <= '9') {
            long long tot = 0;
            for (const char *q = cs; *q >= '0' && *q <= '9'; q++)
                tot = tot * 10 + (*q - '0');
            if (tot > 0) gSelfExpectedBytes = gSelfResumeOffset + tot;
        }
    }
    id src = location ? asString(M(location, "path")) : NULL;
    if (!src || !gSelfDestPath) return;
    if (!gSelfResumeDataUsed && status == 206 && gSelfResumeOffset > 0 &&
        fileSizeOf(gSelfDestPath) == gSelfResumeOffset) {
        // Range resume accepted: append the remainder to the
        // partial file instead of replacing it. (Resume-data
        // tasks are excluded above: their location file is
        // already complete, appending would corrupt the IPA.)
        id fhCls2 = CLS("NSFileHandle");
        id out = (fhCls2 && responds(fhCls2, "fileHandleForWritingAtPath:"))
            ? M1(fhCls2, "fileHandleForWritingAtPath:", gSelfDestPath) : NULL;
        id inD = M1(CLS("NSData"), "dataWithContentsOfFile:", src);
        BOOL appended = NO;
        if (out && inD && responds(out, "seekToEndOfFile") &&
            responds(out, "writeData:")) {
            MV(out, "seekToEndOfFile");
            MV1(out, "writeData:", inD);
            appended = YES;
        }
        if (out) MV(out, "closeFile");
        if (!appended) {
            if (gSelfError) MV(gSelfError, "release");
            gSelfError = retain(nsstr(
                "\xe4\xb8\x8b\xe8\xbd\xbd\xe6\x96\x87\xe4\xbb\xb6\xe6\x97\xa0\xe6\xb3\x95\xe4\xbf\x9d\xe5\xad\x98\xe5\x88\xe4\xb8\xb4\xe6\x97\xb6\xe7\x9b\xae\xe5\xbd\x95\xe3\x80\x82"));
            return;
        }
        gSelfDownloadDone = YES;
        validateAndBeginInstall(); // immediate host install trigger
        return;
    }
    gSelfResumeOffset = 0; // 200 full body replaces any partial
    removePath(gSelfDestPath);
    if (!movePath(src, gSelfDestPath) && !copyPath(src, gSelfDestPath)) {
        if (gSelfError) MV(gSelfError, "release");
        gSelfError = retain(nsstr(
            "\xe4\xb8\x8b\xe8\xbd\xbd\xe6\x96\x87\xe4\xbb\xb6\xe6\x97\xa0\xe6\xb3\x95\xe4\xbf\x9d\xe5\xad\x98\xe5\x88\xb0\xe4\xb8\xb4\xe6\x97\xb6\xe7\x9b\xae\xe5\xbd\x95\xe3\x80\x82"));
        return;
    }
    gSelfDownloadDone = YES;
    validateAndBeginInstall(); // immediate host install trigger
}
static void helperDlFinish(id self, SEL cmd, id session, id task, id location) {
    id job = dlJobForTask(task);
    if (!job) return;
    if (dictGet(job, "task") != task) return; // stale pre-retry task
    dlLoad(job);
    helperDlFinishInner(self, cmd, session, task, location);
    dlSave();
}
static BOOL startSelfDownloadAttempt(void) {
    if (!gSelfCandidates ||
        gSelfCandidateIndex < 0 ||
        gSelfCandidateIndex >= (NSInteger)MCount(gSelfCandidates))
        return NO;
    id dlURL = MAt(gSelfCandidates, (NSUInteger)gSelfCandidateIndex);
    if (!dlURL) return NO;
    if (gSelfError) { MV(gSelfError, "release"); gSelfError = NULL; }
    gSelfDownloadDone = NO;
    gSelfStage = 0;
    gSelfRetryPending = NO;
    gSelfLastPct = -1;
    gSelfStart = nowSeconds();
    if (gSelfRetryCount == 0) { // fresh update: no partial reuse
        gSelfResumeOffset = 0; gSelfExpectedBytes = -1;
        if (gSelfResumeData) { MV(gSelfResumeData, "release"); gSelfResumeData = NULL; }
        removePath(gSelfDestPath);
    } else if (!gSelfResumeData) {
        // Resume from the partial file we already validated.
        long long have = fileSizeOf(gSelfDestPath);
        gSelfResumeOffset = have > 0 ? have : 0;
        if (gSelfResumeOffset == 0) removePath(gSelfDestPath);
    } else {
        // Resume-data task reports/writes the whole file; an
        // offset here double-counts progress and breaks append.
        gSelfResumeOffset = 0;
    }
    gSelfResumeDataUsed = NO;
    // Shared BACKGROUND session: simultaneous tasks, and the
    // system keeps them downloading after leaving this page,
    // backgrounding, or locking (see dlSharedSession).
    id session = dlSharedSession();
    // Plain request for the source-original link, exactly as
    // published: NO custom User-Agent/Accept headers. Custom
    // headers get forwarded across GitHub's 302 to the signed
    // release-assets URL, and a truncated browser UA is exactly
    // the kind of thing edge rules treat differently from a
    // plain system request (the same link answers 302->200 to
    // a plain external request but 404'd on device). Let
    // NSURLSession send its own headers and follow the redirect
    // (see helperDlRedirect, which also strips any custom
    // headers from the proposed redirect request).
    id reqCls = CLS("NSMutableURLRequest");
    id req = (reqCls && responds(reqCls, "requestWithURL:cachePolicy:timeoutInterval:"))
        ? ((id (*)(id, SEL, id, NSUInteger, double))objc_msgSend)(reqCls,
            S("requestWithURL:cachePolicy:timeoutInterval:"), dlURL, 0, 300.0)
        : NULL;
    if (req) {
        if (responds(req, "setAllowsCellularAccess:"))
            MVB(req, "setAllowsCellularAccess:", YES);
        if (responds(req, "setAllowsExpensiveNetworkAccess:"))
            MVB(req, "setAllowsExpensiveNetworkAccess:", YES);
        if (responds(req, "setAllowsConstrainedNetworkAccess:"))
            MVB(req, "setAllowsConstrainedNetworkAccess:", YES);
    }
    if (req && gSelfResumeOffset > 0 && !gSelfResumeData &&
        responds(req, "setValue:forHTTPHeaderField:")) {
        id range = appendStr(nsstr("bytes="), llString(gSelfResumeOffset));
        range = appendStr(range, nsstr("-"));
        ((void (*)(id, SEL, id, id))objc_msgSend)(req,
            S("setValue:forHTTPHeaderField:"), range, nsstr("Range"));
    }
    id task = NULL;
    if (session && gSelfResumeData &&
        responds(session, "downloadTaskWithResumeData:"))
        task = M1(session, "downloadTaskWithResumeData:", gSelfResumeData);
    if (task) gSelfResumeDataUsed = YES;
    else if (gSelfResumeData) {
        // Stale/invalid resume data: drop it and Range-resume
        // from the partial file (or restart) instead of failing.
        MV(gSelfResumeData, "release"); gSelfResumeData = NULL;
        long long have = fileSizeOf(gSelfDestPath);
        gSelfResumeOffset = have > 0 ? have : 0;
        if (req && gSelfResumeOffset > 0 &&
            responds(req, "setValue:forHTTPHeaderField:")) {
            id range = appendStr(nsstr("bytes="), llString(gSelfResumeOffset));
            range = appendStr(range, nsstr("-"));
            ((void (*)(id, SEL, id, id))objc_msgSend)(req,
                S("setValue:forHTTPHeaderField:"), range, nsstr("Range"));
        }
    }
    if (!task && session && req && responds(session, "downloadTaskWithRequest:"))
        task = M1(session, "downloadTaskWithRequest:", req);
    if (!task) return NO;
    if (gSelfSession && gSelfSession != session) MV(gSelfSession, "release");
    if (gSelfTask && gSelfTask != task) MV(gSelfTask, "release");
    gSelfInstallTriggered = NO;
    gSelfSession = retain(session);
    gSelfTask = retain(task);
    // Stamp identity for background-relaunch reconstruction.
    if (responds(task, "setTaskDescription:")) {
        id desc = nsstr("lcsg1\n");
        desc = appendStr(desc, gSelfDestPath ? gSelfDestPath : nsstr(""));
        desc = appendStr(desc, nsstr("\n"));
        desc = appendStr(desc, gSelfWorkDir ? gSelfWorkDir : nsstr(""));
        desc = appendStr(desc, nsstr("\n"));
        desc = appendStr(desc, gSelfName ? gSelfName : nsstr(""));
        desc = appendStr(desc, nsstr("\n"));
        desc = appendStr(desc, gSelfBundle ? gSelfBundle : nsstr(""));
        desc = appendStr(desc, nsstr("\n"));
        desc = appendStr(desc, asString(M(dlURL, "absoluteString")) ?
                         asString(M(dlURL, "absoluteString")) : nsstr(""));
        desc = appendStr(desc, nsstr("\n"));
        desc = appendStr(desc, gSelfVersion ? gSelfVersion : nsstr(""));
        MV1(task, "setTaskDescription:", desc);
    }
    dlSave(); // task -> job mapping before any callback
    id msg = nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe4\xb8\x8b\xe8\xbd\xbd"); // 正在下载
    if (dlActiveCount() > 1) {
        msg = appendStr(msg, llString(dlActiveCount()));
        msg = appendStr(msg, nsstr("个"));
    }
    msg = appendStr(msg, nsstr("\xef\xbc\x9a")); // ：
    msg = appendStr(msg, gSelfName);
    if (gSelfRetryCount > 0) {
        msg = appendStr(msg, nsstr(" ("));
        msg = appendStr(msg, nsstr("\xe9\x87\x8d\xe8\xaf\x95 ")); // 重试
        msg = appendStr(msg, llString(gSelfRetryCount));
        msg = appendStr(msg, nsstr("/10)"));
    }
    dlShowProgress(msg);
    // Highest task priority: background-session tasks default
    // to low scheduling priority and crawl in the foreground.
    if (responds(task, "setPriority:"))
        ((void (*)(id, SEL, float))objc_msgSend)(task, S("setPriority:"), 1.0f);
    MV(task, "resume");
    return YES;
}
// Interrupted download (network drop mid-IPA, expired signed
// redirect, ...): retry the SAME source-original link. Never
// guess variant links -- their 404s used to mask the real
// interruption in the failure alert.
//
// Retries are DELAYED with backoff, not immediate: the old
// 3 immediate retries all burned within seconds while the
// device was still offline/background-throttled, then the job
// failed and its resume data was thrown away, so a slow
// background download that dropped once restarted from zero
// (or failed outright). Now up to 10 reconnects, 3s doubling
// to 60s; the timer only runs while the host process runs, so
// time spent suspended/offline does not burn retries -- the
// pending retry fires on wake/foreground and resumes from
// resume-data / Range offset instead of starting over.
static BOOL tryRetrySameDownload(void);
static void helperDlRetry(id self, SEL cmd, id jid) {
    (void)self; (void)cmd;
    id job = dlJobForId(jid);
    if (!job) return;
    dlLoad(job);
    gSelfRetryPending = NO;
    if (gSelfBgTask) { bgTaskEnd(gSelfBgTask); gSelfBgTask = 0; }
    if (!gSelfBusy || gSelfStage != 0) { dlSave(); return; }
    if (startSelfDownloadAttempt()) { dlSave(); return; }
    // Session/task could not even be created: schedule again
    // (counts as another retry) or give up with diagnostics.
    if (tryRetrySameDownload()) { dlSave(); return; }
    selfFail(nsstr("下载失败：网络中断后重连失败，请检查网络后重试。"));
    dlSave();
}
static BOOL tryRetrySameDownload(void) {
    if (!gSelfBusy || gSelfStage != 0 || !gSelfCandidates) return NO;
    if (gSelfRetryCount >= 10) return NO;
    if (gSelfRetryPending) return YES; // already scheduled
    gSelfRetryCount++;
    double delay = 3.0;
    for (NSInteger i = 1; i < gSelfRetryCount && delay < 60.0; i++)
        delay *= 2.0;
    if (delay > 60.0) delay = 60.0;
    id jid = gDlCurrent ? dictGet(gDlCurrent, "id") : NULL;
    id msg = appendStr(nsstr("网络中断，等待重连续传："),
                       gSelfName ? gSelfName : nsstr(""));
    msg = appendStr(msg, nsstr(" (重试 "));
    msg = appendStr(msg, llString(gSelfRetryCount));
    msg = appendStr(msg, nsstr("/10)"));
    dlShowProgress(msg);
    if (gHelper && jid &&
        responds(gHelper, "performSelector:withObject:afterDelay:")) {
        gSelfRetryPending = YES;
        if (!gSelfBgTask) gSelfBgTask = bgTaskBegin(nsstr("lcsg-dl-retry"));
        dlSave();
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("dlRetry:"), jid, delay);
        return YES;
    }
    if (startSelfDownloadAttempt()) return YES;
    gSelfRetryCount--;
    return NO;
}
// HTTP 404 / dead link / non-IPA payload: try the next candidate
// (older entry URL, then top-level URL) instead of failing.
static BOOL tryNextDownloadCandidate(void) {
    if (!gSelfBusy || gSelfStage != 0 || !gSelfCandidates) return NO;
    while (gSelfCandidateIndex + 1 < (NSInteger)MCount(gSelfCandidates)) {
        gSelfCandidateIndex++;
        gSelfRetryCount = 0; // new link: fresh file, no resume
        if (startSelfDownloadAttempt()) return YES;
    }
    return NO;
}
// Validate the downloaded IPA (size/head/tail, fast local
// reads) and invoke the host installer IMMEDIATELY. Called
// from didFinishDownloading so there is no waiting for
// didComplete, and no completion polling afterwards.
static void validateAndBeginInstall(void) {
    // Validate completeness before handing it to the host
    // installer: size vs Content-Length, ZIP head magic, and
    // the End-Of-Central-Directory record at the tail. (The old
    // check used NSData "count" -- NSData has "length", not
    // "count" -- so it read 0 bytes and rejected every complete
    // download as "not an IPA" with an empty head string.)
    long long fsize = fileSizeOf(gSelfDestPath);
    BOOL headOK = NO, tailOK = NO;
    char hb[40]; int hn = 0;
    id fhCls = CLS("NSFileHandle");
    id fh = (fhCls && responds(fhCls, "fileHandleForReadingAtPath:"))
        ? M1(fhCls, "fileHandleForReadingAtPath:", gSelfDestPath) : NULL;
    if (fh && responds(fh, "readDataOfLength:")) {
        id head = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
            fh, S("readDataOfLength:"), 16);
        NSUInteger hl = (head && responds(head, "length"))
            ? ((NSUInteger (*)(id, SEL))objc_msgSend)(head, S("length")) : 0;
        const unsigned char *b = (head && responds(head, "bytes"))
            ? ((const unsigned char *(*)(id, SEL))objc_msgSend)(head, S("bytes"))
            : NULL;
        headOK = b && hl >= 4 && b[0] == 'P' && b[1] == 'K' &&
            ((b[2] == 3 && b[3] == 4) || (b[2] == 5 && b[3] == 6) ||
             (b[2] == 7 && b[3] == 8));
        if (b) {
            NSUInteger show = hl > 12 ? 12 : hl;
            for (NSUInteger i = 0; i < show && hn < 36; i++) {
                unsigned char c = b[i];
                hb[hn++] = (c >= 32 && c < 127) ? (char)c : '.';
            }
        }
        // Tail: EOCD signature PK\x05\x06 within last 64KB+22.
        if (fsize >= 22 && responds(fh, "seekToFileOffset:")) {
            unsigned long long tailLen = fsize > 65557 ? 65557
                                                       : (unsigned long long)fsize;
            ((void (*)(id, SEL, unsigned long long))objc_msgSend)(
                fh, S("seekToFileOffset:"), (unsigned long long)fsize - tailLen);
            id tail = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(
                fh, S("readDataOfLength:"), (NSUInteger)tailLen);
            NSUInteger tl = (tail && responds(tail, "length"))
                ? ((NSUInteger (*)(id, SEL))objc_msgSend)(tail, S("length")) : 0;
            const unsigned char *tb = (tail && responds(tail, "bytes"))
                ? ((const unsigned char *(*)(id, SEL))objc_msgSend)(tail, S("bytes"))
                : NULL;
            if (tb && tl >= 22)
                for (NSUInteger i = tl - 22 + 1; i-- > 0; )
                    if (tb[i] == 'P' && tb[i+1] == 'K' &&
                        tb[i+2] == 5 && tb[i+3] == 6) { tailOK = YES; break; }
        }
        MV(fh, "closeFile");
    }
    hb[hn] = 0;
    BOOL sizeOK = gSelfExpectedBytes <= 0 || fsize >= gSelfExpectedBytes;
    if (!headOK || !tailOK || !sizeOK || fsize < 1024) {
        // Incomplete (truncated) download: resume from the
        // partial file when the head is a real ZIP; a bad head
        // means restart from zero. Same source link only.
        if (!headOK) {
            gSelfResumeOffset = 0;
            if (gSelfResumeData) { MV(gSelfResumeData, "release"); gSelfResumeData = NULL; }
            removePath(gSelfDestPath);
        }
        if (tryRetrySameDownload()) return;
        if (tryNextDownloadCandidate()) return;
        id notIpa = nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe4\xb8\x8b\xe8\xbd\xbd\xe4\xb8\x8d\xe5\xae\x8c\xe6\x95\xb4\xe6\x88\x96\xe4\xb8\x8d\xe6\x98\xaf\x20IPA\xe3\x80\x82");
        // 下载失败：下载不完整或不是 IPA。
        notIpa = appendStr(notIpa, nsstr("（HTTP "));
        notIpa = appendStr(notIpa, llString(gSelfHTTPStatus));
        notIpa = appendStr(notIpa, nsstr("，"));
        notIpa = appendStr(notIpa, llString(fsize));
        notIpa = appendStr(notIpa, nsstr("/"));
        notIpa = appendStr(notIpa, llString(gSelfExpectedBytes));
        notIpa = appendStr(notIpa, nsstr(" 字节，开头 "));
        notIpa = appendStr(notIpa, hn > 0 ? nsstr(hb) : nsstr("-"));
        notIpa = appendStr(notIpa, nsstr("）。\n"));
        notIpa = appendStr(notIpa, candidateHostsString());
        selfFail(notIpa);
        return;
    }
    gSelfStart = nowSeconds();
    // Download first: only now, with a validated IPA on disk,
    // hand it to the host installer (host choice + model append).
    beginSelfInstall();
}
static void helperDlCompleteInner(id self, SEL cmd, id session, id task, id error) {
    (void)self; (void)cmd;
    (void)session;
    if (gSelfInstallTriggered) return; // install already queued/done
    if (task && gSelfTask && task != gSelfTask) return; // retry task
    // Shared background session stays alive for other downloads.
    if (gSelfSession) { MV(gSelfSession, "release"); gSelfSession = NULL; }
    if (gSelfTask) { MV(gSelfTask, "release"); gSelfTask = NULL; }
    if (!gSelfBusy) return;
    if (gSelfRedirectURL && !gSelfRedirectTried) {
        gSelfRedirectTried = YES;
        id cands = newArray(); arrAdd(cands, gSelfRedirectURL);
        if (gSelfCandidates) MV(gSelfCandidates, "release");
        gSelfCandidates = retain(cands);
        gSelfCandidateIndex = 0; gSelfRetryCount = 0;
        if (gSelfError) { MV(gSelfError, "release"); gSelfError = NULL; }
        if (startSelfDownloadAttempt()) return;
    }
    if (error || gSelfError || !gSelfDownloadDone) {
        // Keep NSURLSession resume data for a true breakpoint
        // resume on the retry (network drop mid-download).
        id ui = error ? M(error, "userInfo") : NULL;
        id rd = dictGet(ui, "NSURLSessionDownloadTaskResumeData");
        if (rd) {
            if (gSelfResumeData) MV(gSelfResumeData, "release");
            gSelfResumeData = retain(rd);
        }
        // A 4xx (except 408/429) is a dead link, not a drop:
        // reconnecting to it 10 times only delays the fallback
        // candidate. 5xx/408/429 and network errors reconnect.
        BOOL deadLink = gSelfHTTPStatus >= 400 && gSelfHTTPStatus < 500 &&
                        gSelfHTTPStatus != 408 && gSelfHTTPStatus != 429;
        if (!deadLink && tryRetrySameDownload()) return;
        if (tryNextDownloadCandidate()) return;
        id msg = nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xe3\x80\x82"); // 下载失败。
        id detail = gSelfError ? gSelfError
            : asString(M(error, "localizedDescription"));
        if (detail && strLen(detail) > 0)
            msg = appendStr(appendStr(msg, nsstr("\n")), detail);
        msg = appendStr(msg, nsstr("\n"));
        msg = appendStr(msg, candidateHostsString());
        selfFail(msg);
        return;
    }
    validateAndBeginInstall();
}
static void helperDlComplete(id self, SEL cmd, id session, id task, id error) {
    id job = dlJobForTask(task);
    if (!job) return;
    if (dictGet(job, "task") != task) return; // stale pre-retry task
    dlLoad(job);
    helperDlCompleteInner(self, cmd, session, task, error);
    dlSave();
}
static BOOL startSelfUpdateMode(id record, id candidateURLs, NSInteger mode) {
    if (!candidateURLs || MCount(candidateURLs) == 0) return NO;
    // Same app already downloading: do not start a duplicate.
    // Different apps download simultaneously (own job each).
    id wantBundle = dictGet(record, "bundle");
    if (gDlJobs && wantBundle) {
        id jobs = M(gDlJobs, "allValues");
        for (NSUInteger i = 0; i < MCount(jobs); i++) {
            id job = MAt(jobs, i);
            id b = dictGet(job, "bundle");
            if (b && responds(b, "isEqualToString:") &&
                ((BOOL (*)(id, SEL, id))objc_msgSend)(b, S("isEqualToString:"), wantBundle)) {
                dlReshowProgress();
                return YES;
            }
        }
    }
    dlSave(); // preserve any in-flight job's working set
    enumerateHostInstallers();
    id diag = retain(gSelfDiag);
    if (!gDlJobs) gDlJobs = retain(newDict());
    id job = newDict();
    id jid = dlNumI(gDlNextId++);
    dictSet(job, "id", jid);
    ((void (*)(id, SEL, id, id))objc_msgSend)(gDlJobs,
        S("setObject:forKey:"), job, jid);
    dlLoad(job); // fresh NULL working set for this download
    gSelfDiag = diag;
    gSelfBusy = YES;
    gSelfName = retain(dictGet(record, "name") ? dictGet(record, "name") : nsstr(""));
    gSelfBundle = retain(dictGet(record, "bundle") ? dictGet(record, "bundle") : nsstr(""));
    gSelfVersion = retain(dictGet(record, "version") ? dictGet(record, "version") : nsstr(""));
    id initVer = NULL;
    findExistingApp(gSelfBundle, gSelfName, NULL, &initVer);
    gSelfInitialVersion = retain(initVer);
    // Persistent dir, not tmp: iOS purges temporaryDirectory
    // while the host is backgrounded/killed, which deleted the
    // partial IPA and made resume restart from zero.
    id dlDir = pathJoin(prefsDir(), "downloads");
    makeDir(dlDir);
    id work = pathJoin(dlDir, "LCSourcesGridUpdate-");
    work = appendStr(work, llString((long long)nowSeconds()));
    work = appendStr(work, nsstr("-"));
    work = appendStr(work, llString(dlInt(job, "id", 0)));
    work = appendStr(work, nsstr("-"));
    work = appendStr(work, sanitizeStem(gSelfBundle));
    gSelfWorkDir = retain(work);
    if (!makeDir(gSelfWorkDir)) {
        selfFail(nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe4\xb8\xb4\xe6\x97\xb6\xe7\x9b\xae\xe5\xbd\x95\xe6\x97\xa0\xe6\xb3\x95\xe5\x88\x9b\xe5\xbb\xba\xe3\x80\x82"));
        return YES;
    }
    gSelfDestPath = retain(pathJoin(gSelfWorkDir, "App.ipa"));
    gSelfCandidates = retain(candidateURLs);
    gSelfCandidateIndex = 0;
    gSelfRetryCount = 0;
    gSelfInstallMode = mode;
    gAwaitingInstallChoice = NO;
    gSelfHTTPStatus = 0; gSelfRedirectTried = NO;
    gSelfInstallTriggered = NO;
    dlSave();
    if (!startSelfDownloadAttempt()) {
        // Skip unusable candidates, then fail with diagnostics.
        if (tryNextDownloadCandidate()) { dlSave(); return YES; }
        selfFail(nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9aNSURLSession\x20\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8\xe3\x80\x82"));
        return YES;
    }
    dlSave();
    return YES;
}

// Upstream LC install choice (LCAppListView installReplaceAlert):
// when an app with the same bundle ID exists, original shows
// title 安装, tip 已有相同包名的App存在。请从下列App中选择一个替换或安装为新App。,
// options 安装为新App / <existing folder> (destructive) / 终止安装.
// Replace copies old config+dataUUID+container (keep data);
// install-as-new uses a timestamp folder and leaves the old app.
static void helperUpdateChoice(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger tag = senderTag(sender);
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    if (!gAwaitingInstallChoice) return;
    gAwaitingInstallChoice = NO;
    if (tag == 2) { // terminate install
        hideToast();
        selfCleanup(NO); // drop the downloaded IPA, install nothing
        showToast(nsstr("\xe5\xb7\xb2\xe5\x8f\x96\xe6\xb6\x88\xe5\xae\x89\xe8\xa3\x85"));
        // cancelled
        return;
    }
    // IPA is already downloaded and validated; install now with
    // the mode chosen on the current page.
    gSelfInstallMode = tag == 1 ? 1 : 0;
    beginSelfInstall();
}
static BOOL startSelfUpdate(id record, id candidateURLs) {
    if (!candidateURLs || MCount(candidateURLs) == 0) return NO;
    // Download FIRST (source-original link, progress toast).
    // No install-choice panel yet: it is shown on the current
    // page only after the IPA is downloaded and validated
    // (showInstallChoiceAfterDownload), so cancelling the
    // choice never leaves a half-started download, and a failed
    // download never asks a pointless question. Mode is set by
    // the choice then; 0 here is just the default.
    return startSelfUpdateMode(record, candidateURLs, 0);
}
// Called after the IPA download validates. If a same-bundle app
// exists, show the original-style choice panel right here on the
// current (source) page; helperUpdateChoice then installs with
// the chosen mode. No same-bundle app: install directly, no
// panel (same as upstream). Never switches to the App tab.

// ---- direct source-link update ----
// User request: no candidate guessing. Tapping update re-fetches
// THIS app's own source JSON, locates the bundleID's latest
// entry, and downloads that entry's downloadURL exactly as the
// source published it. (The old path tried guessed GitHub
// tag/file-name variants after the original link; when the
// original download was interrupted mid-way -- One reached 30%
// on device -- every variant 404'd and the final alert showed
// the variants' HTTP 404, masking the real interruption. The
// published One link itself answers 302 -> 200 externally.)
// Fresh-link lookup is per-request (ctx dict), so locating one
// app's source link never blocks starting another download.
// Absolute http(s) link: use it exactly as published, no
// rewriting/encoding. Only a link NSURL refuses outright gets
// the percent-encoding fallback; relative links resolve
// against the source address.
static id originalURLFromString(id s, id srcAddr) {
    id t = cleanURLString(s);
    if (!t) return NULL;
    if (urlStringHasScheme(t)) {
        id cls = CLS("NSURL");
        id u = (cls && responds(cls, "URLWithString:"))
            ? M1(cls, "URLWithString:", t) : NULL;
        id scheme = u ? M(u, "scheme") : NULL;
        if (u && (strEq(scheme, "http") || strEq(scheme, "https")) &&
            M(u, "host"))
            return u;
    }
    return resolveURLString(t, srcAddr);
}
static BOOL bundleIdEqual(id a, id b) {
    if (!nonEmptyStr(a) || !nonEmptyStr(b)) return NO;
    id la = responds(a, "lowercaseString") ? M(a, "lowercaseString") : a;
    id lb = responds(b, "lowercaseString") ? M(b, "lowercaseString") : b;
    return la && lb && responds(la, "isEqualToString:") &&
        ((BOOL (*)(id, SEL, id))objc_msgSend)(la, S("isEqualToString:"), lb);
}
static void freshLinkDoneMain(void *ctx);
// Background: fetch the source JSON, find this bundleID, take
// its latest entry's downloadURL (appVersionFields already
// orders latest versions[] entry first). Result in gFresh*.
static void freshLinkWork(void *ctx) {
    id req = (id)ctx; // retained ctx dict
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id record = dictGet(req, "record");
    id srcAddr = dictGet(req, "srcAddr");
    id bundle = record ? dictGet(record, "bundle") : NULL;
    id foundURL = NULL, foundVer = NULL, foundBuild = NULL, foundDl = NULL;
    id foundDls = NULL, foundBroken = NULL;
    // Always re-fetch the source JSON on tap: the previous
    // 2-minute locate cache could hand back the link from
    // before the publisher replaced the release asset, and
    // that stale GitHub link 404s (Reloc 1.0.5 -> 1.0.7).
    // fetchURLData already ignores the local URL cache and
    // sends no-cache headers, so this is the current link.
    id data = srcAddr ? fetchURLData(srcAddr) : NULL;
    id obj = data ? jsonFromData(data) : NULL;
    id apps = NULL;
    if (isKind(obj, "NSDictionary")) apps = dictGet(obj, "apps");
    else if (isKind(obj, "NSArray")) apps = obj;
    if (isKind(apps, "NSArray") && bundle) {
        const char *bundleKeys[] = {"bundleIdentifier", "bundleID",
            "bundleId", "id"};
        for (NSUInteger i = 0; i < MCount(apps); i++) {
            id a = MAt(apps, i);
            if (!isKind(a, "NSDictionary")) continue;
            if (!bundleIdEqual(firstField(a, bundleKeys, 4), bundle))
                continue;
            id ver = NULL, build = NULL, download = NULL, downloads = NULL;
            id broken = NULL;
            appVersionFields(a, &ver, &build, &download, &downloads, &broken);
            if (!download) continue;
            // Several entries for one bundleID: keep the newest.
            if (foundDl &&
                compareVersionBuild(ver, build, foundVer, foundBuild) <= 0)
                continue;
            foundVer = ver; foundBuild = build; foundDl = download;
            foundDls = downloads; foundBroken = broken;
        }
    }
    if (foundDl) foundURL = originalURLFromString(foundDl, srcAddr);
    if (foundURL) dictSet(req, "url", foundURL);
    if (foundVer) dictSet(req, "version", foundVer);
    if (foundBuild) dictSet(req, "build", foundBuild);
    if (foundDl) dictSet(req, "download", foundDl);
    if (foundDls && MCount(foundDls) > 0)
        dictSet(req, "downloads", foundDls);
    if (foundBroken) dictSet(req, "linkBroken", foundBroken);
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, req, freshLinkDoneMain);
}
static void freshLinkDoneMain(void *ctx);
static void freshLinkDoneMain(void *ctx) {
    id req = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id record = dictGet(req, "record");
    id url = dictGet(req, "url");
    id freshVer = dictGet(req, "version");
    id freshBuild = dictGet(req, "build");
    id freshDl = dictGet(req, "download");
    id freshBroken = dictGet(req, "linkBroken");
    if (record && freshBroken) {
        // The source itself marks this link broken (upstream
        // release deleted, e.g. Reloc 1.0.7) and publishes no
        // backup mirror: downloading would only 404 again. Say
        // so plainly, drop it from the update count, and stop.
        // A later manual refresh re-checks: if the source fixes
        // the link, the mark clears and the update returns.
        dictSet(record, "linkBroken", freshBroken);
        if (nonEmptyStr(freshVer)) dictSet(record, "version", freshVer);
        hideToast();
        id msg = nsstr("更新失败：源里的下载链接已失效。\n");
        msg = appendStr(msg, freshBroken);
        msg = appendStr(msg, nsstr(
            "\n这是源作者那边的问题（上游安装包已下架），不是定位或编码问题。等源更新链接后点左上角刷新即可；也可以忽略此版本。"));
        showInstallAlert(msg);
        recomputeCounts();
        rebuildContent();
        bgTaskEnd((NSUInteger)dlInt(req, "bgTask", 0));
        if (req) MV(req, "release");
        if (pool) MV(pool, "release");
        return;
    }
    if (record && url) {
        // Link verified not broken by the fresh source fetch.
        dictSet(record, "linkBroken", nsstr(""));
        // Refresh the record to what the source says right now.
        if (nonEmptyStr(freshVer)) dictSet(record, "version", freshVer);
        if (nonEmptyStr(freshBuild)) dictSet(record, "build", freshBuild);
        if (nonEmptyStr(freshDl)) {
            dictSet(record, "download", freshDl);
            id freshDls = dictGet(req, "downloads");
            if (isKind(freshDls, "NSArray") && MCount(freshDls) > 0)
                dictSet(record, "downloads", freshDls);
            else {
                id one = newArray();
                arrAdd(one, freshDl);
                dictSet(record, "downloads", one);
            }
        }
    }
    if (!url && record) {
        // Source re-fetch failed / bundleID not found: fall back
        // to the single cached link, still exactly as published.
        url = originalURLFromString(dictGet(record, "download"),
                                     dictGet(req, "srcAddr"));
    }
    BOOL started = NO;
    if (record && url) {
        // Every link the source itself published for this app,
        // latest entry first: if the first 404s (asset replaced
        // after the JSON was generated), the downloader tries
        // the next published link instead of failing outright.
        // No guessed variants -- source links only.
        id candidates = newArray();
        arrAdd(candidates, url);
        id srcAddr2 = dictGet(req, "srcAddr");
        id dls = dictGet(req, "downloads");
        if (!isKind(dls, "NSArray") || MCount(dls) == 0)
            dls = dictGet(record, "downloads");
        if (isKind(dls, "NSArray")) {
            for (NSUInteger i = 0; i < MCount(dls); i++) {
                id u = originalURLFromString(MAt(dls, i), srcAddr2);
                if (!u) continue;
                BOOL dup = NO;
                for (NSUInteger j = 0; j < MCount(candidates); j++) {
                    id have = MAt(candidates, j);
                    if (have && responds(have, "isEqual:") &&
                        ((BOOL (*)(id, SEL, id))objc_msgSend)(
                            have, S("isEqual:"), u)) { dup = YES; break; }
                }
                if (!dup) arrAdd(candidates, u);
            }
        }
        started = startSelfUpdate(record, candidates);
    }
    if (!started && dlActiveCount() == 0) {
        hideToast();
        showInstallAlert(nsstr(
            "没有下载链接：重新拉取源后没找到这个软件的下载地址，请点左上角刷新后重试。"));
    } else if (!started) {
        // Other downloads are running: no modal alert over them,
        // but do not leave the stale "locating" toast up either.
        dlShowProgress(nsstr("没有下载链接，请刷新后重试"));
    }
    // Background task only bridged link lookup; the background
    // NSURLSession owns the download from here.
    bgTaskEnd((NSUInteger)dlInt(req, "bgTask", 0));
    if (req) MV(req, "release");
    if (pool) MV(pool, "release");
}
static void installAppAtIndex(NSInteger idx) {
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    // No single-download gate: other apps keep downloading.
    id a = MAt(gApps, (NSUInteger)idx);
    if (!a) return;
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    id srcAddr = sourceAddressForRecord(a);
    if (!nonEmptyStr(srcAddr)) {
        // No source address on record: single cached link as-is.
        id url = originalURLFromString(dictGet(a, "download"), NULL);
        if (url) {
            id candidates = newArray();
            arrAdd(candidates, url);
            if (startSelfUpdate(a, candidates)) return;
        }
        showInstallAlert(nsstr(
            "没有下载链接，请点左上角刷新后重试。"));
        return;
    }
    // Re-fetch this app's source JSON and locate the bundleID's
    // latest downloadURL, then download that one link directly.
    // Per-request ctx: several lookups/downloads run at once.
    id req = newDict();
    dictSet(req, "record", a);
    dictSet(req, "srcAddr", srcAddr);
    retain(req);
    // Bridge backgrounding during lookup; download itself runs
    // on the background session once started.
    {
        NSUInteger bg = bgTaskBegin(nsstr("lcsg-fresh-link"));
        if (bg) dictSet(req, "bgTask", dlNumI((NSInteger)bg));
    }
    id msg = appendStr(nsstr("正在定位源链接："),
                       dictGet(a, "name") ? dictGet(a, "name") : nsstr(""));
    if (dlActiveCount() > 0) dlShowProgress(msg); else showToast(msg);
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, req, freshLinkWork);
    else freshLinkWork(req);
}
static void helperCardTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger idx = senderTag(sender);
    if (gMode == 0) {
        if (gSourceJiggle) return;
        if (nowSeconds() < gSuppressCardTapUntil) return;
        if (idx < 0 || idx >= (NSInteger)MCount(gSources)) return;
        id nm = dictGet(MAt(gSources, (NSUInteger)idx), "name");
        if (gSourceFilter) MV(gSourceFilter, "release");
        gSourceFilter = retain(nm);
        if (gSourceJiggle) setSourceJiggle(NO);
        ensureAppsLoaded(nm);
        gMode = 1;
        gFilter = 0;
        gAnimateNextContent = YES;
        refresh();
    } else if (gFilter == 1) {
        // Updates list: tap opens choice menu (update / ignore
        // this version / ignore forever / cancel), not direct install.
        showIgnoreMenu(idx);
    } else {
        showDetail(idx);
    }
}

// Source-list long press lives on the OVERLAY, not on each card:
// one recognizer for the whole list, hit-testing the card under
// the finger at Began. Per-card recognizers died after one/two
// reorders (cards rebuilt/retagged under them, button tracking
// cancelled the gesture); the overlay recognizer is never
// rebuilt, so reorder/delete keep working indefinitely.
static void ensureSourceListGesture(void) {
    if (!gOverlay || !gHelper) return;
    if (gSourceListGesture &&
        M(gSourceListGesture, "view") == gOverlay) return;
    Class lpCls = objc_getClass("UILongPressGestureRecognizer");
    if (!lpCls) return;
    id lp = M((id)lpCls, "alloc");
    if (!lp || !responds(lp, "initWithTarget:action:")) return;
    lp = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
        lp, S("initWithTarget:action:"), gHelper,
        S("sourceListLongPressed:"));
    if (!lp) return;
    if (responds(lp, "setMinimumPressDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            lp, S("setMinimumPressDuration:"), 0.9);
    MVB(lp, "setCancelsTouchesInView:", NO); // taps/scroll unaffected
    if (responds(lp, "setDelegate:")) MV1(lp, "setDelegate:", gHelper);
    MVB(lp, "setDelaysTouchesBegan:", NO);
    if (responds(lp, "setAllowableMovement:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            lp, S("setAllowableMovement:"), 24);
    if (gSourceListGesture) MV(gSourceListGesture, "release");
    gSourceListGesture = retain(lp);
    MV1(gOverlay, "addGestureRecognizer:", lp);
    MV(lp, "release");
}
static BOOL helperGestureSimultaneous(id self, SEL cmd, id gr, id other) {
    (void)self; (void)cmd;
    // Let the overlay long-press and the back gestures coexist
    // with the content scroll pan; the long-press disables
    // scrolling at Began and takes over the drag, the back
    // gestures only fire on a clear rightward movement.
    if (gr == gSourceBackSwipe || gr == gSourceBackEdgePan)
        return other && gContentScroll && M(other, "view") == gContentScroll;
    return other && gContentScroll && M(other, "view") == gContentScroll;
}
// Back gestures only receive touches inside a source's app list
// (mode 1, incl. updates/search results), below the header/search
// chrome, with no panel open. Everywhere else they are inert, so
// source-list reorder, vertical scrolling and card taps are
// untouched.
static BOOL helperGestureShouldReceiveTouch(id self, SEL cmd, id gr, id touch) {
    (void)self; (void)cmd;
    if (gr != gSourceBackSwipe && gr != gSourceBackEdgePan) return YES;
    if (gMode != 1 || gDragSourceCard) return NO;
    if (gPanelView && !MB(gPanelView, "isHidden")) return NO;
    if (!touch || !gOverlay || !responds(touch, "locationInView:")) return NO;
    CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        touch, S("locationInView:"), gOverlay);
    return pt.y >= gContentTop;
}
static void helperSourceBackSwipe(id self, SEL cmd, id recognizer) {
    (void)recognizer;
    if (gMode != 1) return;
    if (gPanelView && !MB(gPanelView, "isHidden")) return;
    helperBackTapped(self, cmd, NULL);
}
static void helperSourceBackEdgePan(id self, SEL cmd, id recognizer) {
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    if (state == 1) { gSourceBackEdgeFired = NO; return; }
    if (gMode != 1 || gSourceBackEdgeFired) return;
    if (gPanelView && !MB(gPanelView, "isHidden")) return;
    if (!responds(recognizer, "translationInView:")) return;
    CGPoint tr = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
        recognizer, S("translationInView:"), gOverlay);
    // Fire mid-pan once clearly pulled right; on release accept a
    // shorter pull. Vertical drift must stay smaller than the
    // horizontal pull so list scrolling never triggers back.
    CGFloat need = (state == 3) ? 44 : 64;
    if (tr.x >= need && tr.x > (tr.y < 0 ? -tr.y : tr.y)) {
        gSourceBackEdgeFired = YES;
        helperBackTapped(self, cmd, NULL);
    }
}
// Install once on the overlay (never rebuilt, like the source-list
// long-press): left-edge pan (native-style) plus a right swipe
// anywhere in the app list, so returning to the source list does
// not require tapping the top-left back button.
static void ensureSourceBackGestures(void) {
    if (!gOverlay || !gHelper) return;
    if (!gSourceBackSwipe || M(gSourceBackSwipe, "view") != gOverlay) {
        Class swCls = objc_getClass("UISwipeGestureRecognizer");
        id sw = swCls ? M((id)swCls, "alloc") : NULL;
        if (sw && responds(sw, "initWithTarget:action:")) {
            sw = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                sw, S("initWithTarget:action:"), gHelper,
                S("sourceBackSwipe:"));
            if (sw) {
                if (responds(sw, "setDirection:"))
                    ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                        sw, S("setDirection:"), 1); // right
                MVB(sw, "setCancelsTouchesInView:", YES);
                MVB(sw, "setDelaysTouchesBegan:", NO);
                if (responds(sw, "setDelegate:")) MV1(sw, "setDelegate:", gHelper);
                if (gSourceBackSwipe) MV(gSourceBackSwipe, "release");
                gSourceBackSwipe = retain(sw);
                MV1(gOverlay, "addGestureRecognizer:", sw);
                MV(sw, "release");
            }
        }
    }
    if (!gSourceBackEdgePan || M(gSourceBackEdgePan, "view") != gOverlay) {
        Class epCls = objc_getClass("UIScreenEdgePanGestureRecognizer");
        id ep = epCls ? M((id)epCls, "alloc") : NULL;
        if (ep && responds(ep, "initWithTarget:action:")) {
            ep = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                ep, S("initWithTarget:action:"), gHelper,
                S("sourceBackEdgePan:"));
            if (ep) {
                if (responds(ep, "setEdges:"))
                    ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                        ep, S("setEdges:"), 2); // UIRectEdgeLeft
                MVB(ep, "setCancelsTouchesInView:", YES);
                MVB(ep, "setDelaysTouchesBegan:", NO);
                if (responds(ep, "setDelegate:")) MV1(ep, "setDelegate:", gHelper);
                if (gSourceBackEdgePan) MV(gSourceBackEdgePan, "release");
                gSourceBackEdgePan = retain(ep);
                MV1(gOverlay, "addGestureRecognizer:", ep);
                MV(ep, "release");
            }
        }
    }
}
static void helperSourceListLongPressed(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    if (state == 1) {
        // Gate only Began: Changed/Ended/Cancelled must always
        // reach drag handling, or a mid-drag mode/switch change
        // swallows Ended and poisons scroll/drag state forever.
        if (gMode != 0) return;
        if (!gSourceDeleteMode && !gSourceReorderMode) return;
        if (gPanelView && !MB(gPanelView, "isHidden")) return;
        CGPoint opt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
            recognizer, S("locationInView:"), gOverlay);
        if (opt.y < gContentTop) return; // header/search chrome
        if (!gContentScroll || !gSourceCardViews) return;
        BOOL searching = gQuery && responds(gQuery, "length") &&
            ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) > 0;
        if (searching) return;
        CGPoint pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
            recognizer, S("locationInView:"), gContentScroll);
        for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++) {
            id card = MAt(gSourceCardViews, i);
            if (!card) continue;
            CGRect f = MRect(card, "frame");
            if (pt.x >= f.origin.x && pt.x <= f.origin.x + f.size.width &&
                pt.y >= f.origin.y && pt.y <= f.origin.y + f.size.height) {
                gSuppressCardTapUntil = nowSeconds() + 1.0;
                sourceDragBegin(senderTag(card), card, recognizer);
                return;
            }
        }
    } else if (state == 2) sourceDragChanged(recognizer);
    else if (state == 3) sourceDragEnd(NO);
    else if (state == 4 || state == 5) sourceDragEnd(YES);
}
static void helperCardLongPressed(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    id view = M(recognizer, "view");
    NSInteger idx = senderTag(view);
    if (gMode == 0) {
        // Source list: delete choice at the threshold, drag =
        // reorder, each behind its own switch.
        if (!gSourceDeleteMode && !gSourceReorderMode) return;
        if (state == 1) sourceDragBegin(idx, view, recognizer);
        else if (state == 2) sourceDragChanged(recognizer);
        else if (state == 3) sourceDragEnd(NO);
        else if (state == 4 || state == 5) sourceDragEnd(YES);
        return;
    }
    if (state != 1) return; // apps: began only
    if (idx >= 0) showIgnoreMenu(idx);
}
static void helperSourceDeleteSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gSourceDeleteMode = sender && responds(sender, "isOn") && MB(sender, "isOn");
    saveLayout();
    gDataVersion++;
    refresh(); // rebuild cards so recognizers follow the switch
    showSettings();
}
static void helperSourceReorderSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gSourceReorderMode = sender && responds(sender, "isOn") && MB(sender, "isOn");
    if (!gSourceReorderMode && gSourceJiggle) setSourceJiggle(NO);
    saveLayout();
    gDataVersion++;
    refresh(); // rebuild cards so recognizers follow the switch
    showSettings();
}
static void helperAddSourceTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showAddSource();
}
static void helperAddSourcePaste(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id pbCls = CLS("UIPasteboard");
    id pb = pbCls ? M(pbCls, "generalPasteboard") : NULL;
    id text = pb ? M(pb, "string") : NULL;
    if (text && gAddSourceField) MV1(gAddSourceField, "setText:", text);
    else showToast(nsstr("剪贴板里没有链接"));
}
static void helperAddSourceConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    confirmAddSource();
}
static void helperDeleteSourceConfirm(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    deletePendingSource();
}
static void helperPressDown(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    // Touching a source card again cancels the post-reorder
    // rebuild so it never lands under the finger.
    if (sender && gMode == 0 && gSourceCardViews)
        for (NSUInteger i = 0; i < MCount(gSourceCardViews); i++)
            if (MAt(gSourceCardViews, i) == sender) {
                sourceDragCancelPendingRebuild();
                break;
            }
    if (sender && sender != gDragSourceCard) animatePress(sender, YES);
}
static void helperPressUp(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (sender && sender != gDragSourceCard) animatePress(sender, NO);
}
static void helperSourceDragAuto(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    sourceDragAutoScrollStep(arg); // arg = CADisplayLink or NULL
}
static void helperSourceDragRebuild(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (gDragSourceCard || gMode != 0) return;
    rebuildContent(); // fresh cards/recognizers after a reorder
}
static void helperBackTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (MCount(gApps) > 0) recomputeCounts();
    endSpinnerUI();
    gDataVersion++;
    gMode = 0;
    if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
    gFilter = 0;
    gAnimateNextContent = YES;
    refresh();
}
static void helperUpdatesTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gSourceJiggle) setSourceJiggle(NO); // leaving source list
    ensureAppsLoaded(NULL); // in-memory catalogs only, no fetching
    gMode = 1;
    gFilter = 1;
    if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
    gAnimateNextContent = YES;
    refresh();
}
static void helperSettingsTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showSettings();
}
static void helperPanelClose(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gAddSourceField) MV(gAddSourceField, "resignFirstResponder");
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    // tapping outside the install-choice panel = terminate:
    // IPA already downloaded, drop it and install nothing
    if (gAwaitingInstallChoice) {
        gAwaitingInstallChoice = NO;
        hideToast();
        selfCleanup(NO);
        showToast(nsstr("\xe5\xb7\xb2\xe5\x8f\x96\xe6\xb6\x88\xe5\xae\x89\xe8\xa3\x85"));
    }
    if (gPendingRecord) { MV(gPendingRecord, "release"); gPendingRecord = NULL; }
    if (gPendingCandidates) { MV(gPendingCandidates, "release"); gPendingCandidates = NULL; }
    // Closing the dim must hand a live page back: re-assert
    // overlay/scroll interaction instead of trusting residue.
    refresh();
}
static void helperSearchRebuild(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (gQuery && responds(gQuery, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) > 0) {
        if (gSourceJiggle) setSourceJiggle(NO); // search leaves source list
        ensureAppsLoaded(NULL);
        if (gMode == 0) {
            gMode = 1;
            gFilter = 0;
            if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
        }
        refresh();
        return;
    }
    if (gMode == 1 && gFilter == 0 && !gSourceFilter) {
        gMode = 0; // cleared search returns to source grid
        refresh();
        return;
    }
    gDataVersion++;
    refresh();
}
static void helperSearchChanged(id self, SEL cmd, id sender) {
    (void)cmd;
    id text = sender ? M(sender, "text") : NULL;
    if (gSearchPlaceholder)
        MVB(gSearchPlaceholder, "setHidden:",
            text && responds(text, "length") &&
            ((NSUInteger (*)(id, SEL))objc_msgSend)(text, S("length")) > 0);
    if (gQuery) MV(gQuery, "release");
    gQuery = retain(text);
    // debounce: rebuild once typing pauses, not per keystroke
    id cls = CLS("NSObject");
    if (cls && responds(cls, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(cls,
            S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            self, S("searchRebuild:"), NULL);
    if (responds(self, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(self,
            S("performSelector:withObject:afterDelay:"),
            S("searchRebuild:"), NULL, 0.25);
}
static BOOL helperTextFieldReturn(id self, SEL cmd, id field) {
    (void)self; (void)cmd;
    if (field && field == gAddSourceField) { confirmAddSource(); return YES; }
    if (field) MV(field, "resignFirstResponder");
    return YES;
}
static void helperColsTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger cols = senderTag(sender);
    if (cols == 1 || cols == 2) gCols = cols;
    saveLayout();
    gDataVersion++;
    refresh();
    showSettings();
}
static void helperGridSwitchChanged(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gEnabled = sender ? MB(sender, "isOn") : YES;
    gNativeMode = !gEnabled;
    savePrefs();
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gDataVersion++;
    refresh();
}
static void dropWallCacheSrc(void) {
    gWallTried = NO;
    if (gWallImage) { MV(gWallImage, "release"); gWallImage = NULL; }
}
// Wallpaper follows the App page only: no source-page entry,
// picker, or own state. App changes arrive here live.
static void helperWallOnChangedSrc(id self, SEL cmd, id note) {
    (void)self; (void)cmd;
    id info = note ? M(note, "userInfo") : NULL;
    id on = dictGet(info, "on");
    if (!on || !responds(on, "boolValue")) return;
    BOOL v = MB(on, "boolValue");
    id cl = dictGet(info, "cleared");
    BOOL cleared = cl && responds(cl, "boolValue") && MB(cl, "boolValue");
    if (cleared) dropWallCacheSrc();
    if (!cleared && v == gWallOn && (v || !gWallImage)) {
        // still drop cache when turning off / pick replaced file
        if (!v) return;
    }
    gWallOn = v;
    gWallTried = NO;
    if (gWallImage) { MV(gWallImage, "release"); gWallImage = NULL; }
    gDataVersion++;
    refresh();
}
static void helperClearIgnored(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    loadPrefsOnce();
    NSInteger which = senderTag(sender); // 1 this-version, 2 permanent, 0 both
    if (which != 2 && gIgnored) MV(gIgnored, "removeAllObjects");
    if (which != 1 && gIgnoredForever) MV(gIgnoredForever, "removeAllObjects");
    for (NSUInteger i = 0; i < MCount(gApps); i++) {
        id a = MAt(gApps, i);
        if (dictGet(a, "state")) MV1(a, "removeObjectForKey:", nsstr("state"));
    }
    if (MCount(gApps) > 0) recomputeCounts();
    else gCachedUpdateCount = -1;
    savePrefs();
    endSpinnerUI();
    gDataVersion++;
    refresh();
    showSettings();
}
static void endSpinnerUI(void) {
    gManualRefreshing = NO;
    if (gRefreshSpinner) MVB(gRefreshSpinner, "setHidden:", YES);
    gManualGen++; // invalidate pending timeout
    if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
        MV(gRefreshControl, "endRefreshing");
    id rc = gContentScroll ? M(gContentScroll, "refreshControl") : NULL;
    if (rc && responds(rc, "endRefreshing")) MV(rc, "endRefreshing");
}
static void finishManualRefresh(void) {
    gManualRefreshing = NO;
    if (gRefreshSpinner) MVB(gRefreshSpinner, "setHidden:", YES);
    if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
        MV(gRefreshControl, "endRefreshing");
    id rc = gContentScroll ? M(gContentScroll, "refreshControl") : NULL;
    if (rc && rc != gRefreshControl && responds(rc, "endRefreshing"))
        MV(rc, "endRefreshing");
    // While the bg fetch is still running (12s timeout path),
    // gAppsLoadedAll is NO and a savePrefs snapshot would omit
    // cachedApps, erasing the persisted app cache. The fetch
    // completion saves normally when it lands.
    if (!gLoading) savePrefs(); // cache sources + count for next entry
    gDataVersion++;
    refresh();
}
static void helperManualTimeout(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    NSInteger gen = arg ? ((NSInteger (*)(id, SEL))objc_msgSend)(arg, S("integerValue")) : -1;
    if (gManualRefreshing && gen == gManualGen) finishManualRefresh();
}
static void helperReloadTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (gManualRefreshing) {
        if (sender && responds(sender, "endRefreshing"))
            MV(sender, "endRefreshing");
        return;
    }
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gManualRefreshing = YES;
    gManualGen++;
    if (sender && responds(sender, "endRefreshing")) {
        if (gRefreshControl) MV(gRefreshControl, "release");
        gRefreshControl = retain(sender);
    }
    gDataLoaded = NO;
    gAppsLoadedAll = NO;
    if (gAppsLoadedSource) { MV(gAppsLoadedSource, "release"); gAppsLoadedSource = NULL; }
    gDataVersion++;
    refresh(); // header shows spinner immediately
    // Reliable path first: fetch all source JSON + read Caches cache
    // on a bg queue. Also ask the store to refresh so the original
    // plugin stays in sync, but don't depend on its catalogs.
    // Its installed dict is only populated by refreshInstalledApps
    // (async scan); without this it stays empty in grid mode.
    {
        id store = storeShared();
        if (store && responds(store, "refreshInstalledApps"))
            MV(store, "refreshInstalledApps");
    }
    triggerCatalogLoad(YES);
    startDataWork();
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        // catalogs already in memory: parse now; fallback if still missing.
        // Claim the scheduled flag so scheduleCountParse cannot
        // queue a second full parse behind this one.
        gCountParseScheduled = YES;
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("parseAllApps:"), manualGenArg(), 0.3);
        // never spin forever if the store stays silent
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("manualTimeout:"),
            ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                CLS("NSNumber"), S("numberWithInteger:"), gManualGen), 12.0);
    }
}
static void helperDetailInstall(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    installAppAtIndex(senderTag(sender));
}
static void helperDetailIgnore(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger idx = senderTag(sender);
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    id a = MAt(gApps, (NSUInteger)idx);
    NSInteger wasState = appState(a);
    id bundle = dictGet(a, "bundle");
    id latest = dictGet(a, "version");
    if (!nonEmptyStr(latest)) latest = dictGet(a, "build");
    loadPrefsOnce();
    if (bundle && latest && gIgnored &&
        responds(gIgnored, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            gIgnored, S("setObject:forKey:"), latest, bundle);
    afterIgnoreChanged(a, wasState);
    savePrefs();
    endSpinnerUI(); // returning to list: no stuck spinner
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gDataVersion++;
    refresh();
}
static void helperDetailIgnoreForever(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger idx = senderTag(sender);
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    id a = MAt(gApps, (NSUInteger)idx);
    NSInteger wasState = appState(a);
    id bundle = dictGet(a, "bundle");
    loadPrefsOnce();
    if (bundle && gIgnoredForever &&
        responds(gIgnoredForever, "setObject:forKey:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(
            gIgnoredForever, S("setObject:forKey:"), nsstr("1"), bundle);
    afterIgnoreChanged(a, wasState);
    savePrefs();
    endSpinnerUI(); // returning to list: no stuck spinner
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gDataVersion++;
    refresh();
}
static void helperDetailUnignore(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger idx = senderTag(sender);
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    id a = MAt(gApps, (NSUInteger)idx);
    NSInteger wasState = appState(a);
    id bundle = dictGet(a, "bundle");
    loadPrefsOnce();
    if (bundle && gIgnored && responds(gIgnored, "removeObjectForKey:"))
        MV1(gIgnored, "removeObjectForKey:", bundle);
    if (bundle && gIgnoredForever &&
        responds(gIgnoredForever, "removeObjectForKey:"))
        MV1(gIgnoredForever, "removeObjectForKey:", bundle);
    afterIgnoreChanged(a, wasState);
    savePrefs();
    endSpinnerUI(); // returning to list: no stuck spinner
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gDataVersion++;
    refresh();
}
static void helperDetailNative(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gNativeMode = YES;
    refresh();
}
static BOOL gStoreChangedPending = NO;
static void helperStoreChangedWork(id self, SEL cmd, id note);
static void helperSecondarySource(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    id info = arg ? M(arg, "userInfo") : NULL;
    id onNum = info ? M1(info, "objectForKey:", nsstr("on")) : NULL;
    BOOL on = onNum && responds(onNum, "boolValue")
        ? ((BOOL (*)(id, SEL))objc_msgSend)(onNum, S("boolValue")) : NO;
    id view = arg ? M(arg, "object") : NULL;
    if (gSecondaryView) { MV(gSecondaryView, "release"); gSecondaryView = NULL; }
    if (on && view) gSecondaryView = retain(view);
    gBuiltW = 0; // force rebuild at the new host size
    refresh();
}
static void helperStoreChanged(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Entering the page must not auto-load: only a manual refresh
    // reacts to store changes. Host/original-plugin loads are ignored.
    if (!gManualRefreshing) return;
    // The host fires this once per source; running the full
    // parse+scan+rebuild for each was a notification storm.
    // Coalesce bursts into one run 0.4s after the first.
    if (gStoreChangedPending) return;
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:")) {
        gStoreChangedPending = YES;
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("storeChangedWork:"), manualGenArg(), 0.4);
        return;
    }
    helperStoreChangedWork(self, cmd, note);
}
static void helperStoreChangedWork(id self, SEL cmd, id note) {
    (void)self; (void)cmd;
    gStoreChangedPending = NO;
    if (!manualGenMatches(note)) {
        // Leftover from an older refresh; if a newer one is live
        // it may have skipped scheduling behind our pending flag.
        if (gManualRefreshing && gHelper &&
            responds(gHelper, "performSelector:withObject:afterDelay:")) {
            gStoreChangedPending = YES;
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
                S("performSelector:withObject:afterDelay:"),
                S("storeChangedWork:"), manualGenArg(), 0.4);
        }
        return;
    }
    if (!gManualRefreshing) return;
    gDataLoaded = NO;
    gAppsLoadedAll = NO;
    if (gAppsLoadedSource) { MV(gAppsLoadedSource, "release"); gAppsLoadedSource = NULL; }
    loadData(YES);
    ensureAppsLoaded(NULL);
    if (gAppsLoadedAll && !gLoading) { finishManualRefresh(); return; }
    if (!gFallbackScheduled && gHelper &&
        responds(gHelper, "performSelector:withObject:afterDelay:")) {
        gFallbackScheduled = YES;
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("fallbackCheck:"), manualGenArg(), 2.0);
    }
    refresh();
}
static void helperParseAllApps(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    gCountParseScheduled = NO;
    if (!manualGenMatches(arg)) {
        if (gManualRefreshing && !gAppsLoadedAll) scheduleCountParse();
        return;
    }
    if (!gManualRefreshing || gAppsLoadedAll) return;
    loadData(YES);
    ensureAppsLoaded(NULL);
    if (gAppsLoadedAll && !gLoading) { finishManualRefresh(); return; }
    if (!gFallbackScheduled && gHelper) {
        gFallbackScheduled = YES;
        if (responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
                S("performSelector:withObject:afterDelay:"),
                S("fallbackCheck:"), manualGenArg(), 2.0);
        else gFallbackScheduled = NO;
    }
    refresh();
}
static void helperFallbackCheck(id self, SEL cmd, id arg) {
    (void)self; (void)cmd;
    gFallbackScheduled = NO;
    if (!manualGenMatches(arg)) {
        if (gManualRefreshing && !gAppsLoadedAll && gHelper &&
            responds(gHelper, "performSelector:withObject:afterDelay:")) {
            gFallbackScheduled = YES;
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
                S("performSelector:withObject:afterDelay:"),
                S("fallbackCheck:"), manualGenArg(), 2.0);
        }
        return;
    }
    if (!gManualRefreshing || gAppsLoadedAll || gLoading) return;
    ensureAppsLoaded(NULL);
    if (gAppsLoadedAll && !gLoading) { finishManualRefresh(); return; }
    startDataWork();
}
static void helperInstall(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    refresh();
}

// ---- hooks ----
static IMP origViewDidAppear = NULL;
static IMP origViewWillAppear = NULL;
static IMP origSetSelectedIndex = NULL;
static IMP origSetSelectedVC = NULL;
static IMP origViewDidLayout = NULL;
static IMP origPresentVC = NULL;
static IMP origTraitChange = NULL;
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
static void hookViewDidAppear(id self, SEL cmd, BOOL animated) {
    if (origViewDidAppear)
        ((void (*)(id, SEL, BOOL))origViewDidAppear)(self, cmd, animated);
    if (classNameContains(self, "LCSVBrowser") ||
        isKind(self, "UITabBarController") || isSelectedTabVC(self))
        refresh();
}
static void hookViewWillAppear(id self, SEL cmd, BOOL animated) {
    if (origViewWillAppear)
        ((void (*)(id, SEL, BOOL))origViewWillAppear)(self, cmd, animated);
    if (classNameContains(self, "LCSVBrowser")) refresh();
}
// Host gate + coalescing for the tab hooks, mirroring the App
// module: the swizzles sit on UIKit classes, so a guest app's own
// tab controller (same process) used to fire a full source-page
// refresh, and one host tab switch drives several selection
// paths that each refreshed synchronously. Only the host tab
// controller counts; the first refresh stays synchronous
// (anti-flash), repeats on the same selection within 50ms are
// skipped with one trailing async re-assert.
static id hostTabBarController(void) {
    id root = rootVC();
    return root ? findTabBarController(root, 0) : NULL;
}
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
    refresh(); // synchronous, no exposed frame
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
static CGFloat gLayoutW = 0, gLayoutH = 0;
static void hookViewDidLayout(id self, SEL cmd) {
    if (origViewDidLayout)
        ((void (*)(id, SEL))origViewDidLayout)(self, cmd);
    if (gRefreshing) return;
    // Cheap gate first: with no overlay/panel/gear on screen there
    // is nothing to relayout, so guest VC layout passes (same
    // process) never reach the selected-tab tree walk below.
    BOOL overlayUp = gOverlay && !MB(gOverlay, "isHidden");
    BOOL chromeUp = (gPanelView && !MB(gPanelView, "isHidden")) ||
                    (gFloatBtn && !MB(gFloatBtn, "isHidden"));
    if (!overlayUp && !chromeUp) return;
    // Stale-vs-effective-size is direct evidence regardless of
    // which VC laid out (final rotation layout can land on a VC
    // failing the identity gate below). Judge against the
    // authoritative size (status bar / safe area / scene), not
    // window bounds: after a landscape return the host view AND
    // window can both keep the swapped size, matching each
    // other while the cards sit on the wrong half until some
    // later refresh. Refresh synchronously in this layout pass
    // so the cards return immediately on uprighting.
    {
        id hv0 = hostView();
        if (hv0) {
            CGRect hb = MRect(hv0, "bounds");
            CGSize eff = effectiveHostSize(hv0);
            if (eff.width > 0 && eff.height > 0 &&
                (hb.size.width != eff.width ||
                 hb.size.height != eff.height ||
                 (overlayUp && gBuiltW > 0 &&
                  (gBuiltW != eff.width || gBuiltH != eff.height)))) {
                // First pass immediate; throttle repeats so an
                // unsettled size verdict cannot spin refresh
                // from layout passes in a self-sustaining loop.
                static double lastImmediateAt = 0;
                double now = nowSeconds();
                if (now > 0 && lastImmediateAt > 0 &&
                    now - lastImmediateAt < 0.25) return;
                lastImmediateAt = now;
                refresh();
                return;
            }
        }
    }
    if (!classNameContains(self, "LCSVBrowser") && !isSelectedTabVC(self)) return;
    // Compare the HOST bounds, not this VC's: nav/browser views
    // can differ by insets and alternating layout passes would
    // otherwise look like a size change every time.
    id hv = hostView();
    if (!hv) return;
    CGRect b = MRect(hv, "bounds");
    if (b.size.width <= 0 || b.size.height <= 0) return;
    BOOL sizeChanged = b.size.width != gLayoutW || b.size.height != gLayoutH;
    gLayoutW = b.size.width; gLayoutH = b.size.height;
    if (!sizeChanged) return;
    if (gOverlay && !MB(gOverlay, "isHidden")) {
        if (b.size.width != gBuiltW || b.size.height != gBuiltH) refresh();
        return;
    }
    // Overlay hidden (native mode): a visible panel / float gear
    // still has to follow rotation, or the dim/panel/gear keep
    // the old orientation's frame (grey, off-screen, dead taps).
    if ((gPanelView && !MB(gPanelView, "isHidden")) ||
        (gFloatBtn && !MB(gFloatBtn, "isHidden")))
        refresh();
}

// Appearance (dark/light) switched while staying on the page:
// nothing else fires, so chrome/cards kept the old mode until the
// next tab switch. Refresh on the trait change; the built-dark
// signature check rebuilds only when the mode truly flipped.
static void hookTraitChange(id self, SEL cmd, id prev) {
    if (origTraitChange)
        ((void (*)(id, SEL, id))origTraitChange)(self, cmd, prev);
    if (!classNameContains(self, "LCSVBrowser") &&
        !isKind(self, "UITabBarController") && !isSelectedTabVC(self)) return;
    NSInteger prevStyle = (prev && responds(prev, "userInterfaceStyle"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(prev, S("userInterfaceStyle")) : 0;
    id tc = M(self, "traitCollection");
    NSInteger curStyle = (tc && responds(tc, "userInterfaceStyle"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(tc, S("userInterfaceStyle")) : 0;
    if (prevStyle == curStyle) return;
    // Async: let new traits propagate to the overlay first.
    scheduleRefresh();
}
static void hookPresentVC(id self, SEL cmd, id presented, BOOL animated, id completion) {
    // Redirect the host install alert (anchored to the App tab)
    // onto the visible source page. Narrow: only during a
    // pending source-page install, only when the presenter is
    // off-window or inside the App tab subtree (anchored
    // invisibly below the source overlay, so its presentation
    // must move to the source presenter to be seen/tappable)
    // and the presented VC is an alert / SwiftUI presentation.
    // Everything else is untouched.
    if (origPresentVC && presented && self &&
        nowSeconds() < gHostAlertPendingUntil && pageState() == 1 &&
        (isKind(presented, "UIAlertController") ||
         classNameContains(presented, "Presentation") ||
         classNameContains(presented, "Hosting"))) {
        id selfView = M(self, "view");
        if ((selfView && !M(selfView, "window")) ||
            isInAppTabSubtree(self)) {
            id presenter = topVisibleVC();
            if (presenter && presenter != self &&
                !M(presenter, "presentedViewController")) {
                gHostAlertSaw = YES;
                ((void (*)(id, SEL, id, BOOL, id))origPresentVC)(
                    presenter, cmd, presented, animated, completion);
                return;
            }
        }
    }
    if (origPresentVC)
        ((void (*)(id, SEL, id, BOOL, id))origPresentVC)(
            self, cmd, presented, animated, completion);
}
static void swizzleOne(const char *clsName, const char *selName, IMP hook, IMP *origOut) {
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
    swizzleOne("UIViewController", "viewDidAppear:", (IMP)hookViewDidAppear, &origViewDidAppear);
    swizzleOne("UIViewController", "viewWillAppear:", (IMP)hookViewWillAppear, &origViewWillAppear);
    swizzleOne("UITabBarController", "setSelectedIndex:", (IMP)hookSetSelectedIndex, &origSetSelectedIndex);
    swizzleOne("UITabBarController", "setSelectedViewController:", (IMP)hookSetSelectedVC, &origSetSelectedVC);
    swizzleOne("UIViewController", "viewDidLayoutSubviews", (IMP)hookViewDidLayout, &origViewDidLayout);
    swizzleOne("UIViewController", "presentViewController:animated:completion:", (IMP)hookPresentVC, &origPresentVC);
    swizzleOne("UIViewController", "traitCollectionDidChange:", (IMP)hookTraitChange, &origTraitChange);
}
static void installCallback(void *ctx) {
    (void)ctx;
    loadPrefsOnce();
    loadLayoutOnce();
    if (!gHelper) {
        Class nsObject = objc_getClass("NSObject");
        Class helperCls = objc_getClass("LCSourcesGridHelper");
        if (!helperCls && nsObject) {
            helperCls = objc_allocateClassPair(nsObject, "LCSourcesGridHelper", 0);
            if (helperCls) {
                class_addMethod(helperCls, S("installGrid:"), (IMP)helperInstall, "v@:@");
                class_addMethod(helperCls, S("cardTapped:"), (IMP)helperCardTapped, "v@:@");
                class_addMethod(helperCls, S("cardLongPressed:"), (IMP)helperCardLongPressed, "v@:@");
                class_addMethod(helperCls, S("sourceListLongPressed:"), (IMP)helperSourceListLongPressed, "v@:@");
                class_addMethod(helperCls, S("sourceJiggleDone:"), (IMP)helperSourceJiggleDone, "v@:@");
                class_addMethod(helperCls, S("sourceJiggleTap:"), (IMP)helperSourceJiggleTap, "v@:@");
                class_addMethod(helperCls, S("sourceExitJiggle:"), (IMP)helperSourceExitJiggle, "v@:@");
                class_addMethod(helperCls, S("gestureRecognizer:shouldRecognizeSimultaneouslyWithGestureRecognizer:"), (IMP)helperGestureSimultaneous, "B@:@@");
                class_addMethod(helperCls, S("gestureRecognizer:shouldReceiveTouch:"), (IMP)helperGestureShouldReceiveTouch, "B@:@@");
                class_addMethod(helperCls, S("sourceBackSwipe:"), (IMP)helperSourceBackSwipe, "v@:@");
                class_addMethod(helperCls, S("sourceBackEdgePan:"), (IMP)helperSourceBackEdgePan, "v@:@");
                class_addMethod(helperCls, S("sourceDeleteSwitchChanged:"), (IMP)helperSourceDeleteSwitch, "v@:@");
                class_addMethod(helperCls, S("sourceReorderSwitchChanged:"), (IMP)helperSourceReorderSwitch, "v@:@");
                class_addMethod(helperCls, S("addSourceTapped:"), (IMP)helperAddSourceTapped, "v@:@");
                class_addMethod(helperCls, S("addSourcePaste:"), (IMP)helperAddSourcePaste, "v@:@");
                class_addMethod(helperCls, S("addSourceConfirm:"), (IMP)helperAddSourceConfirm, "v@:@");
                class_addMethod(helperCls, S("deleteSourceConfirm:"), (IMP)helperDeleteSourceConfirm, "v@:@");
                class_addMethod(helperCls, S("pressDown:"), (IMP)helperPressDown, "v@:@");
                class_addMethod(helperCls, S("pressUp:"), (IMP)helperPressUp, "v@:@");
                class_addMethod(helperCls, S("sourceDragAutoScroll:"), (IMP)helperSourceDragAuto, "v@:@");
                class_addMethod(helperCls, S("sourceDragRebuild:"), (IMP)helperSourceDragRebuild, "v@:@");
                class_addMethod(helperCls, S("backTapped:"), (IMP)helperBackTapped, "v@:@");
                class_addMethod(helperCls, S("updatesTapped:"), (IMP)helperUpdatesTapped, "v@:@");
                class_addMethod(helperCls, S("settingsTapped:"), (IMP)helperSettingsTapped, "v@:@");
                class_addMethod(helperCls, S("panelClose:"), (IMP)helperPanelClose, "v@:@");
                class_addMethod(helperCls, S("searchChanged:"), (IMP)helperSearchChanged, "v@:@");
                class_addMethod(helperCls, S("textFieldShouldReturn:"), (IMP)helperTextFieldReturn, "B@:@");
                class_addMethod(helperCls, S("colsTapped:"), (IMP)helperColsTapped, "v@:@");
                class_addMethod(helperCls, S("gridSwitchChanged:"), (IMP)helperGridSwitchChanged, "v@:@");
                class_addMethod(helperCls, S("wallOnChanged:"), (IMP)helperWallOnChangedSrc, "v@:@");
                class_addMethod(helperCls, S("searchRebuild:"), (IMP)helperSearchRebuild, "v@:@");
                class_addMethod(helperCls, S("clearIgnored:"), (IMP)helperClearIgnored, "v@:@");
                class_addMethod(helperCls, S("reloadTapped:"), (IMP)helperReloadTapped, "v@:@");
                class_addMethod(helperCls, S("detailInstall:"), (IMP)helperDetailInstall, "v@:@");
                class_addMethod(helperCls, S("updateChoice:"), (IMP)helperUpdateChoice, "v@:@");
                class_addMethod(helperCls, S("detailIgnore:"), (IMP)helperDetailIgnore, "v@:@");
                class_addMethod(helperCls, S("detailIgnoreForever:"), (IMP)helperDetailIgnoreForever, "v@:@");
                class_addMethod(helperCls, S("detailUnignore:"), (IMP)helperDetailUnignore, "v@:@");
                class_addMethod(helperCls, S("detailNative:"), (IMP)helperDetailNative, "v@:@");
                class_addMethod(helperCls, S("storeChanged:"), (IMP)helperStoreChanged, "v@:@");
                class_addMethod(helperCls, S("secondarySource:"), (IMP)helperSecondarySource, "v@:@");
        class_addMethod(helperCls, S("storeChangedWork:"), (IMP)helperStoreChangedWork, "v@:@");
                class_addMethod(helperCls, S("parseAllApps:"), (IMP)helperParseAllApps, "v@:@");
                class_addMethod(helperCls, S("fallbackCheck:"), (IMP)helperFallbackCheck, "v@:@");
                class_addMethod(helperCls, S("manualTimeout:"), (IMP)helperManualTimeout, "v@:@");
                class_addMethod(helperCls, S("silentPoll:"), (IMP)helperSilentPoll, "v@:@");
                class_addMethod(helperCls, S("silentHideToast:"), (IMP)helperSilentHideToast, "v@:@");
                class_addMethod(helperCls, S("toastFadeDone:"), (IMP)helperToastFadeDone, "v@:@");
                class_addMethod(helperCls, S("selfPoll:"), (IMP)helperSelfPoll, "v@:@");
                class_addMethod(helperCls, S("hostInstallNow:"), (IMP)helperHostInstallNow, "v@:@");
                class_addMethod(helperCls, S("hostAlertWatch:"), (IMP)helperHostAlertWatch, "v@:@");
                class_addMethod(helperCls, S("dlRetry:"), (IMP)helperDlRetry, "v@:@");
                class_addMethod(helperCls, S("URLSession:downloadTask:didWriteData:totalBytesWritten:totalBytesExpectedToWrite:"), (IMP)helperDlWrite, "v@:@@qqq");
                class_addMethod(helperCls, S("URLSession:downloadTask:didFinishDownloadingToURL:"), (IMP)helperDlFinish, "v@:@@@");
                class_addMethod(helperCls, S("URLSession:task:didCompleteWithError:"), (IMP)helperDlComplete, "v@:@@@");
                objc_registerClassPair(helperCls);
            }
        }
        if (helperCls) gHelper = retain(M((id)helperCls, "new"));
    }
    installSwizzles();
    // Reconnect the background download session immediately:
    // downloads that continued while the host was backgrounded
    // or killed deliver their pending callbacks to this session.
    dlSharedSession();
    if (!gObservers && gHelper) {
        gObservers = YES;
        id center = M(CLS("NSNotificationCenter"), "defaultCenter");
        const char *names[3] = {"LCSourceView.storeChanged",
                                "LCSourceView.catalog",
                                "LCSourceView.appUpdateChanged"};
        for (int i = 0; i < 3; i++) {
            if (center && responds(center, "addObserver:selector:name:object:"))
                ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                    center, S("addObserver:selector:name:object:"),
                    gHelper, S("storeChanged:"), nsstr(names[i]), NULL);
        }
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("secondarySource:"),
                nsstr("LCSecondarySourceNotification"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("wallOnChanged:"),
                nsstr("LCWallpaperOnChanged"), NULL);
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("sourceExitJiggle:"),
                nsstr("LCExitJiggleNotification"), NULL);
        // Returning from background/lock fires no viewDidAppear
        // for the already-visible page, so stale panel/anchor/
        // overlay state would persist until a tab switch.
        // installGrid: is just refresh() (signature-skip cheap).
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("installGrid:"),
                nsstr("UIApplicationDidBecomeActiveNotification"), NULL);
        // Uprighting after a landscape-video return fires no host
        // transition/layout when the scene is already portrait
        // (or stuck landscape); physical rotation is the trigger
        // that always fires. refresh() gates off in a guest.
        id dev = M(CLS("UIDevice"), "currentDevice");
        if (dev && responds(dev, "beginGeneratingDeviceOrientationNotifications"))
            MV(dev, "beginGeneratingDeviceOrientationNotifications");
        if (center && responds(center, "addObserver:selector:name:object:"))
            ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
                center, S("addObserver:selector:name:object:"),
                gHelper, S("installGrid:"),
                nsstr("UIDeviceOrientationDidChangeNotification"), NULL);
    }
    refresh();
}
__attribute__((constructor)) static void lcSourcesGridInit(void) {
    // host check: only activate where Applications/ exists (LC host)
    id appsDir = pathJoin(documentsPath(), "Applications");
    if (!appsDir || !fileExists(appsDir)) return;
    dispatch_async_f(&_dispatch_main_q, NULL, installCallback);
}
