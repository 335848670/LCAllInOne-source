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
typedef struct dispatch_queue_s *dispatch_queue_t;
extern struct dispatch_queue_s _dispatch_main_q;
extern void dispatch_async_f(dispatch_queue_t q, void *ctx, void (*fn)(void *));
static void refresh(void);
static void rescanApps(void);
static BOOL appsCountChanged(void);
static void scheduleAddFlowCheck(void);
static BOOL addFlowPresentedActive(void);
static void finishAddFlow(void);
static void presentGridAddPicker(void);
static void updatePageIndicator(void);
static void dragEnd(BOOL cancelled);
static BOOL isPluginView(id v);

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

// ---- msg helpers (all nil-safe; respondsToSelector checked where risky) ----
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
    Class c = objc_getClass(cls);
    return c && responds(o, "isKindOfClass:") &&
           ((BOOL (*)(id, SEL, Class))objc_msgSend)(o, S("isKindOfClass:"), c);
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
static BOOL gDragMode = YES;        // v11.3: long-press drag gate, persisted
static BOOL gEditLoaded = NO;
static BOOL gAddFlowHidden = NO;    // v11: overlay temp-hidden for add flow
static double gAddFlowStart = 0;    // add-flow start time (poll timeout)
static BOOL gAddFlowSeenPresented = NO; // picker/menu was presented
static NSInteger gAddFlowQuietChecks = 0; // consecutive no-modal checks
static BOOL gAddFlowCheckScheduled = NO;
static NSInteger gScanState = 0;    // 0 none, 1 scanning (bg), 2 done
static BOOL gRescanPending = NO;    // rescan requested while scanning
static double gLastScanStart = 0;   // entry-rescan throttle
static NSInteger gDataVersion = 0;  // bumped when app data changes
static NSInteger gBuiltVersion = -1;
static BOOL gBuiltDark = NO;
static BOOL gBuiltWall = NO;
static id gWallImage = NULL;        // downscaled wallpaper cache, retained
static BOOL gWallLoaded = NO;
static BOOL gWallAvgSet = NO;       // v11.5 wallpaper avg color cached
static CGFloat gWallAvgR = 0, gWallAvgG = 0, gWallAvgB = 0;
static id gCustomIcons = NULL;      // cached downscaled custom icons
static double gSuppressTapUntil = 0; // swallow tap after long-press menu
static BOOL gRefreshing = NO;       // reentrancy guard
static BOOL gScanned = NO;          // app list scanned once
static BOOL gGridBuilt = NO;
static NSInteger gLayoutMode = 0;   // v11.17: 0=two, 1=four, 3=three (2=native, removed)
static NSInteger gBuiltLayout = -1;
static id gHelper = NULL;
static id gOverlay = NULL;          // UIScrollView, retained
static id gSettingsBtn = NULL;      // single settings entry, retained
static id gAddBtn = NULL;           // "+ add" button in header, retained
static id gSettingsView = NULL;     // settings panel dim view, retained
static id gGridSwitch = NULL;       // UISwitch in panel (owned by panel)
static id gEditSwitch = NULL;       // edit-mode UISwitch (owned by panel)
static id gDragSwitch = NULL;       // drag-mode UISwitch (owned by panel)
static id gWallView = NULL;         // wallpaper UIImageView, retained
static id gShadeView = NULL;        // dim shade over wallpaper, retained
static id gHeaderView = NULL;       // overlay's own title bar, retained
static id gPageControl = NULL;      // v11.6 custom house+dots indicator, retained
static NSInteger gIndicatorPages = -1, gIndicatorPage = -1;
static NSInteger gIndicatorHome = -1; // v11.8 house position cache
static BOOL gIndicatorWall = NO;
static NSInteger gCurrentPage = 0;  // v11.5 current page
static NSInteger gHomePage = 0;     // v11.8 fixed home screen, persisted
static CGFloat gBuiltHeight = 0;
static NSInteger gPageCount = 1;
static CGFloat gHeaderHeight = 95; // safeTop + 48, set in refresh
static CGFloat gBottomArea = 150;  // v11.7 indicator+tab reserve (content pad)
static CGFloat gBuiltBottomArea = 0, gBuiltHeaderH = 0;
static CGFloat gBuiltTopPad = 0;
static id gMenuView = NULL;         // long-press menu overlay, retained
static id gGridAddToast = NULL;     // in-grid add/install toast, retained
static id gGridAddToastLabel = NULL;
static id gRenameField = NULL;      // UITextField in rename panel, retained
static NSInteger gSelected = -1;     // selected app index for menu/rename/icon
static NSInteger gPickMode = 0;      // 0 = app icon, 1 = wallpaper
static id gFolders = NULL;          // cached NSMutableArray<NSString*>
static id gNames = NULL;            // cached NSMutableArray<NSString*>
static id gVersions = NULL;         // cached NSMutableArray<NSString*>
static id gBundleIds = NULL;        // cached NSMutableArray<NSString*>
static id gSigs = NULL;             // per-app signature: folder|name|version|bundle|plist/icon mtime+size
static id gIcons = NULL;            // cached NSMutableArray<UIImage*|NSNull>
static CGFloat gBuiltWidth = 0;
static id gColors = NULL;           // cached card base colors (UIColor|NSNull)
static id gCardViews = NULL;        // v11.3 container view per app index
static id gPageViews = NULL;        // v11.3 page containers
static id gPages = NULL;            // v11.8 NSMutableArray<NSMutableArray<NSString*>>
                                    // page 0 = home; gFolders is its flattening
static NSInteger gBuiltCols = 2, gBuiltRows = 1;
static CGFloat gBuiltCellW = 0, gBuiltCellH = 0;
static CGFloat gBuiltRowGap = 12;    // fixed original row gap
static BOOL gDragging = NO, gDragMoved = NO;
static BOOL gWasOnApps = NO;        // v11.3 home screen: re-entry detection
static BOOL gForceHomePage = YES;  // reset to fixed home page on entry
static NSInteger gDragIdx = -1, gDragTarget = -1, gDragEdgeDir = 0;
// v11.8 drag target is (page, insertion pos within page, dragged item
// excluded); provisional = extra empty page created at the right edge
// during a drag, only kept if the app is dropped there.
static NSInteger gDragSrcPage = 0, gDragSrcPos = 0;
static NSInteger gDragTgtPage = 0, gDragTgtPos = 0;
static BOOL gDragProvisional = NO;
static NSInteger gDragAutoDirY = 0;      // vertical auto-scroll direction
static BOOL gDragAutoScheduled = NO;
static id gDragSnapshot = NULL;     // retained snapshot following finger
static CGPoint gDragStart = {0, 0}, gDragLast = {0, 0}, gDragOffset = {0, 0};
static BOOL gSwizzled = NO;
static NSInteger gLastKnownState = -2; // v11.4 last known pageState
static double gInstallTime = 0;       // v11.4 for unknown-state cover window
static BOOL gAssumeApps = NO;         // v11.4 willAppear of App VC
static BOOL gEarlyInstall = NO;       // v11.4 constructor sync phase
static BOOL gGuestActive = NO;        // v11.9 guest app launched from grid
static double gGuestLaunchTime = 0;   // v11.9 launch timestamp
static BOOL gGuestReturnReady = NO;   // v11.9 host page re-appeared/active
static BOOL gObserversInstalled = NO; // v11.9 lifecycle observers
static double gLastRecoverTime = 0;   // v11.9 layout recovery throttle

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
    id dv = dict ? M1(dict, "objectForKey:", nsstr("__dragMode__")) : NULL;
    if (dv && responds(dv, "boolValue")) gDragMode = MB(dv, "boolValue");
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
        // v11.17: native-one (2) removed -> map old value to two;
        // valid values are 0=two, 1=four, 3=three
        if (gLayoutMode != 0 && gLayoutMode != 1 && gLayoutMode != 3)
            gLayoutMode = 0;
    }
    id hv = dict ? M1(dict, "objectForKey:", nsstr("__homePage__")) : NULL;
    if (hv && responds(hv, "integerValue")) {
        gHomePage = ((NSInteger (*)(id, SEL))objc_msgSend)(hv, S("integerValue"));
        if (gHomePage < 0) gHomePage = 0; // upper clamp needs page count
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
        id dnum = ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gDragMode);
        if (dnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
            dict, S("setObject:forKey:"), dnum, nsstr("__dragMode__"));
        if (responds(numCls, "numberWithInteger:")) {
            id lnum = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), gLayoutMode);
            if (lnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), lnum, nsstr("__layoutMode__"));
            id hnum = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), gHomePage);
            if (hnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), hnum, nsstr("__homePage__"));
        }
    }
    id path = customPlistPath();
    if (path && responds(dict, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
            dict, S("writeToFile:atomically:"), path, YES);
}
static void saveEditMode(void) { savePrefs(); }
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
    {
        id numCls = CLS("NSNumber");
        if (numCls && responds(numCls, "numberWithInteger:")) {
            id hnum = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), gHomePage);
            if (hnum) ((void (*)(id, SEL, id, id))objc_msgSend)(
                dict, S("setObject:forKey:"), hnum, nsstr("__homePage__"));
        }
    }
    if (gPages) {
        id pagesCopy = M(CLS("NSMutableArray"), "array");
        if (pagesCopy) {
            for (NSUInteger i = 0; i < MCount(gPages); i++) {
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
// During a drag an extra provisional empty screen may exist past the
// last real one (created by dwelling at the right edge).
static NSInteger effectivePageCount(void) {
    return realPageCount() + ((gDragging && gDragProvisional) ? 1 : 0);
}
// v11.8: user-chosen fixed home screen (default first page),
// clamped to the screens that currently exist.
static NSInteger effectiveHomePage(void) {
    NSInteger h = gHomePage;
    if (h < 0) h = 0;
    if (h > realPageCount() - 1) h = realPageCount() - 1;
    return h;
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
    // unassigned (new) apps -> fixed home screen end (v11.8: the
    // user-chosen home page, default first), in scan order
    NSInteger homeIdx = gHomePage;
    if (homeIdx < 0) homeIdx = 0;
    if (homeIdx > (NSInteger)MCount(out) - 1)
        homeIdx = (NSInteger)MCount(out) - 1;
    id home = MAt(out, (NSUInteger)homeIdx);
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
// After a scan: load __pages__ (or migrate: no __pages__ yet means
// everything on the home screen in __order__ sequence, which is the
// scan order), clean it up, flatten, and persist if anything changed
// (migration, new app placed home, uninstalled record removed,
// empty sub-screen dropped).
static void reconcilePagesAfterScan(void) {
    if (!gFolders) return;
    id dict = loadCustomNames();
    id saved = dict ? M1(dict, "objectForKey:", nsstr("__pages__")) : NULL;
    BOOL changed = NO;
    id pages;
    if (saved && isKind(saved, "NSArray")) {
        pages = normalizePages(saved, gFolders, &changed);
    } else {
        // migration from <=v11.7: all apps home, original order
        pages = retain(M(CLS("NSMutableArray"), "array"));
        id home = M(CLS("NSMutableArray"), "array");
        for (NSUInteger i = 0; i < MCount(gFolders); i++)
            MV1(home, "addObject:", MAt(gFolders, i));
        if (home) MV1(pages, "addObject:", home);
        changed = YES;
    }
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
    if (gHomePage > realPageCount() - 1) {
        gHomePage = realPageCount() - 1; // home screen gone: clamp
        changed = YES;
    }
    if (gHomePage < 0) { gHomePage = 0; changed = YES; }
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
    (void)dark; // never a dark placeholder, by design (v11.18)
    id cls = CLS("UIColor");
    if (!cls) return NULL;
    if (gWallAvgSet && responds(cls, "colorWithRed:green:blue:alpha:"))
        return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
            cls, S("colorWithRed:green:blue:alpha:"),
            gWallAvgR, gWallAvgG, gWallAvgB, 1.0);
    // system light: white in light mode; in dark mode
    // systemBackgroundColor is black, so pin a light tone instead
    if (responds(cls, "colorWithRed:green:blue:alpha:"))
        return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
            cls, S("colorWithRed:green:blue:alpha:"), 0.96, 0.96, 0.97, 1.0);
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
    // v8: saturation boost so card colors read clearly (v7 washed out)
    CGFloat avg = (r + g + b) / 3;
    r = avg + (r - avg) * 1.45; g = avg + (g - avg) * 1.45; b = avg + (b - avg) * 1.45;
    if (r < 0) r = 0; if (r > 1) r = 1;
    if (g < 0) g = 0; if (g > 1) g = 1;
    if (b < 0) b = 0; if (b > 1) b = 1;
    if (dark) { r *= 0.45; g *= 0.45; b *= 0.45; }
    else { r += (1 - r) * 0.50; g += (1 - g) * 0.50; b += (1 - b) * 0.50; }
    if (lumOut) *lumOut = 0.299 * r + 0.587 * g + 0.114 * b;
    id colorCls = CLS("UIColor");
    if (!colorCls) return NULL;
    return ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
        colorCls, S("colorWithRed:green:blue:alpha:"),
        r, g, b, hasWallpaper ? 0.35 : 0.55); // v11.5 more glass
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
static void scanDoneCallback(void *ctx) {
    (void)ctx;
    // Anti-flash: keep existing cards only when NOTHING changed.
    // The old check compared folder names only, so an in-place
    // update (same .app folder, e.g. One 1.7.2 -> 2.0.1 installed
    // by the host installer) was discarded and the grid kept
    // showing the old version/icon forever. Signatures cover
    // folder+name+version+bundle+Info.plist/icon stamps.
    BOOL unchanged = gGridBuilt && gFolders && gPages && gScanFolders &&
        strArrayEqual(gFolders, gScanFolders) &&
        strArrayEqual(gNames, gScanNames) &&
        strArrayEqual(gVersions, gScanVersions) &&
        strArrayEqual(gBundleIds, gScanBundleIds) &&
        (!gSigs || !gScanSigs || strArrayEqual(gSigs, gScanSigs));
    if (unchanged) {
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
    (void)ctx;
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
        if (best) {
            id iconPath = M1(appPath, "stringByAppendingPathComponent:", best);
            id imgCls = CLS("UIImage");
            if (imgCls && iconPath && responds(imgCls, "imageWithContentsOfFile:"))
                icon = ((id (*)(id, SEL, id))objc_msgSend)(
                    imgCls, S("imageWithContentsOfFile:"), iconPath);
        }
        if (icon) icon = downscaleImage(icon, 144);
        id customIcon = loadImageAt(customIconPath(entry));
        if (customIcon) customIcon = downscaleImage(customIcon, 144);
        // Signature: any in-place update changes version and/or
        // Info.plist/icon stamps, so scanDone rebuilds the cards.
        id sig = sigAppend(NULL, entry);
        sig = sigAppend(sig, name);
        sig = sigAppend(sig, version);
        sig = sigAppend(sig, bundleId);
        sig = sigAppend(sig, fileStamp(plistPath));
        sig = sigAppend(sig, best ? best : nsstr("-"));
        sig = sigAppend(sig, best
            ? fileStamp(M1(appPath, "stringByAppendingPathComponent:", best))
            : nsstr("-"));
        sig = sigAppend(sig, fileStamp(customIconPath(entry)));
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
    gScanFolders = foldersOut; gScanNames = namesOut; gScanVersions = versionsOut;
    gScanIcons = iconsOut; gScanColors = colorsOut; gScanCustom = customOut;
    gScanBundleIds = bundleOut; gScanSigs = sigsOut;
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, scanDoneCallback);
}
static void scanAppsAsync(void) {
    if (gScanState != 0) return;
    gScanState = 1;
    gLastScanStart = nowSeconds();
    // dispatch_get_global_queue via dlsym (not in libSystem stub)
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, NULL, scanWorkCallback);
    else scanWorkCallback(NULL);
}
// v11: drop cached scan so next build picks up newly added apps.
static void rescanApps(void) {
    if (gScanState == 1) { // scan running: run once more after it,
        gRescanPending = YES; // install may land mid-scan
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
// Entry/appear rescan, throttled so viewWillAppear+viewDidAppear+
// tab hooks firing together start one bg scan, not three.
static void rescanAppsOnEntry(void) {
    if (!gEnabled || gAddFlowHidden || gDragging) return;
    if (gScanState == 1) { gRescanPending = YES; return; }
    double now = nowSeconds();
    if (gScanned && gLastScanStart > 0 && now - gLastScanStart < 1.5) {
        // Install may have landed just after that scan started:
        // one delayed rescan (addFlowRescan re-checks App page).
        if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("addFlowRescan:"), NULL, 1.6);
        return;
    }
    rescanApps();
}

// v11.4 glass: simulated frosted glass (translucent dynamic tint +
// top highlight gradient + 1pt light border). Real per-card
// UIVisualEffectView blur over a paging scroll view janks; this
// reads as glass over wallpaper at zero blur cost.
static void applyGlass(id card, CGFloat w, CGFloat h, CGFloat radius, BOOL dark) {
    if (!card) return;
    id layer = M(card, "layer");
    if (layer) {
        MVD(layer, "setCornerRadius:", radius);
        MVD(layer, "setBorderWidth:", 1);
        id bc = M(CLS("UIColor"), "whiteColor");
        if (bc && responds(bc, "colorWithAlphaComponent:"))
            bc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                bc, S("colorWithAlphaComponent:"), dark ? 0.35 : 0.55);
        id cg = bc ? M(bc, "CGColor") : NULL;
        if (cg && responds(layer, "setBorderColor:"))
            ((void (*)(id, SEL, id))objc_msgSend)(layer, S("setBorderColor:"), cg);
    }
    Class gradCls = objc_getClass("CAGradientLayer");
    if (!gradCls) return;
    id grad = M((id)gradCls, "layer");
    if (!grad) return;
    MVRect(grad, "setFrame:", rectMake(0, 0, w, h));
    MVD(grad, "setCornerRadius:", radius);
    id white = M(CLS("UIColor"), "whiteColor");
    id c1 = white, c2 = white;
    if (white && responds(white, "colorWithAlphaComponent:")) {
        c1 = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
            white, S("colorWithAlphaComponent:"), dark ? 0.22 : 0.38);
        c2 = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
            white, S("colorWithAlphaComponent:"), 0.02);
    }
    id colors = M(CLS("NSMutableArray"), "array");
    if (colors && c1 && c2) {
        id cg1 = M(c1, "CGColor"), cg2 = M(c2, "CGColor");
        if (cg1) MV1(colors, "addObject:", cg1);
        if (cg2) MV1(colors, "addObject:", cg2);
        MV1(grad, "setColors:", colors);
    }
    id locs = M(CLS("NSMutableArray"), "array");
    id numCls = CLS("NSNumber");
    if (locs && numCls && responds(numCls, "numberWithDouble:")) {
        MV1(locs, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 0.0));
        MV1(locs, "addObject:", ((id (*)(id, SEL, double))objc_msgSend)(
            numCls, S("numberWithDouble:"), 0.55));
        MV1(grad, "setLocations:", locs);
    }
    if (layer && responds(layer, "addSublayer:"))
        MV1(layer, "addSublayer:", grad);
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
static CGFloat topPadForSize(CGFloat width, CGFloat height) {
    return gHeaderHeight + (isLandscapeSize(width, height) ? 12 : 18); // v11.16 moderate top gap
}
static CGFloat bottomReserveForSize(CGFloat width, CGFloat height) {
    return isLandscapeSize(width, height) ? 106 : 150;
}
static CGFloat pageViewportHeight(CGFloat height) {
    return height; // full-screen page, v11.7 style
}

// v11.8: vertical content height for one screen holding itemCount
// apps (no limit). At least height+1 so an empty/short screen still
// pull-to-top bounces; bottom reserve lets the last row scroll up
// clear of the indicator/tab bar.
static CGFloat pageContentHeight(NSInteger itemCount, NSInteger cols,
                                 CGFloat cellH, CGFloat topPad,
                                 CGFloat width, CGFloat height) {
    CGFloat h = pageViewportHeight(height) + 1;
    if (itemCount > 0 && cols > 0) {
        NSInteger rowsNeeded = (itemCount + cols - 1) / cols;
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
    MVB(sv, "setShowsHorizontalScrollIndicator:", NO);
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
    MVB(sv, "setBounces:", YES);
    MVB(sv, "setAlwaysBounceVertical:", vertical);
    MVB(sv, "setAlwaysBounceHorizontal:", !vertical);
    MVL(sv, "setContentInsetAdjustmentBehavior:", 2); // never
    if (responds(sv, "setContentInset:")) {
        SGEdgeInsets z; z.top = 0; z.left = 0; z.bottom = 0; z.right = 0;
        ((void (*)(id, SEL, SGEdgeInsets))objc_msgSend)(
            sv, S("setContentInset:"), z);
    }
    if (responds(sv, "setDecelerationRate:"))
        ((void (*)(id, SEL, CGFloat))objc_msgSend)(
            sv, S("setDecelerationRate:"), 0.998); // normal rate
}
// One vertical-scroll page container (screen) inside the horizontal
// paging overlay. Directional lock on both axes keeps a vertical
// scroll inside a screen from fighting the horizontal page swipe.
static id makePageView(NSInteger pg, CGFloat width, CGFloat height,
                       CGFloat contentH) {
    id pv = M(CLS("UIScrollView"), "alloc");
    if (!pv) return NULL;
    pv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        pv, S("initWithFrame:"), rectMake(pg * width, 0, width, height));
    if (!pv) return NULL;
    MVB(pv, "setPagingEnabled:", NO);
    hideScrollIndicators(pv);
    pinBounce(pv, YES);
    MVB(pv, "setDirectionalLockEnabled:", YES);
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
        scanAppsAsync();
        if (!gFolders) return; // overlay already opaque: no original list
    }
    NSInteger mode = gLayoutMode;
    if (mode != 0 && mode != 1 && mode != 3) mode = 0; // native removed
    BOOL landscape = isLandscapeSize(width, height);
    // v11.7/v11.17: landscape adds columns (2->4, 3->5, 4->6) so
    // cards keep a sane width instead of stretching across 800pt+.
    NSInteger cols = landscape ? ((mode == 0) ? 4 : (mode == 3) ? 5 : 6)
                               : ((mode == 0) ? 2 : (mode == 3) ? 3 : 4);
    CGFloat gap = 12;
    CGFloat cellW = (width - 32 - gap * (cols - 1)) / cols;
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
    CGFloat availH = height - topPad - bottomReserveForSize(width, height);
    NSInteger rows = (NSInteger)((availH + gap) / (cellH + gap));
    if (rows < 1) rows = 1;
    if (rows > 12) rows = 12;
    CGFloat rowGap = gap;
    CGFloat startY = topPad;
    gBuiltRowGap = rowGap;
    (void)rows; // visible rows only; no longer caps apps per screen
    NSUInteger count = MCount(gFolders);
    // v11.8: ensure assignment matches the app list (normally set by
    // reconcilePagesAfterScan; repair in memory if ever inconsistent,
    // unknown apps go to the home screen end, never auto-paged).
    if (gFolders) {
        NSUInteger flat = 0;
        for (NSInteger pg = 0; pg < realPageCount(); pg++)
            flat += (NSUInteger)pageItemCount(pg);
        if (!gPages || flat != count) {
            BOOL ch = NO;
            id fixed = normalizePages(gPages, gFolders, &ch);
            if (gPages) MV(gPages, "release");
            gPages = fixed;
            reorderArraysToPages();
            count = MCount(gFolders);
        }
    }
    NSInteger pages = realPageCount();
    // keep current page across rebuilds when possible
    // v11.6 rotation: keep the page we were on (clamped to the new
    // page count). Deriving it from contentOffset/newWidth is wrong
    // mid-rotation, when the offset still uses the old width.
    NSInteger curPage = gCurrentPage;
    // v11.18.1: a pending entry定位 rebuilds directly on the chosen
    // home page instead of page 0 (refresh reasserts the offset).
    if (gForceHomePage && gPages && gScanState == 2)
        curPage = effectiveHomePage();
    if (curPage < 0) curPage = 0;
    if (curPage > pages - 1) curPage = pages - 1;
    gBuiltCols = cols; gBuiltRows = rows;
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
    // only now, with data ready, clear old subviews (snapshot by index;
    // v2 hang was while(count>0) on the snapshot copy)
    id subs = M(gOverlay, "subviews");
    NSUInteger subCount = MCount(subs);
    for (NSUInteger i = 0; i < subCount; i++)
        MV(MAt(subs, i), "removeFromSuperview");

    id customNames = loadCustomNames();
    BOOL hasWallpaper = gWallLoaded ? (gWallImage != NULL)
                                     : fileExists(wallpaperPath());
    BOOL dark = isDarkMode(gOverlay);
    id fontCls = CLS("UIFont");
    // one vertical-scroll page container per screen; outer view
    // pages horizontally, inner page scrolls vertically without a
    // count limit and gives pull-to-top bounce (v11.1/v11.8)
    for (NSInteger pg = 0; pg < pages; pg++) {
        CGFloat contentH = pageContentHeight(pageItemCount(pg), cols,
                                             cellH, startY, width, height);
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
    }
    NSUInteger idxCounter = 0;
    for (NSInteger pg = 0; pg < pages; pg++) {
     for (NSInteger inPage = 0; inPage < pageItemCount(pg); inPage++) {
        NSUInteger idx = idxCounter++;
        if (idx >= count) break;
        NSInteger col = inPage % cols;
        NSInteger row = inPage / cols;
        CGFloat x = 16 + col * (cellW + gap);
        CGFloat y = startY + row * (cellH + rowGap);
        id pageParent = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                            ? MAt(gPageViews, (NSUInteger)pg) : NULL;
        if (!pageParent) {
            if (gCardViews) MV1(gCardViews, "addObject:", M(CLS("NSNull"), "null"));
            continue;
        }
        // v11.3: one container per app so drag can move/hide it whole
        id container = M(CLS("UIView"), "alloc");
        if (!container) {
            if (gCardViews) MV1(gCardViews, "addObject:", M(CLS("NSNull"), "null"));
            continue;
        }
        container = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            container, S("initWithFrame:"), rectMake(x, y, cellW, cellH));
        MVB(container, "setUserInteractionEnabled:", YES);
        MV1(pageParent, "addSubview:", container);
        if (gCardViews) MV1(gCardViews, "addObject:", container);
        MV(container, "release");
        id parent = container;

        // card background with dynamic color from icon average color
        id card = M(CLS("UIView"), "alloc");
        CGFloat lum = dark ? 0 : 1;
        if (card) {
            card = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                card, S("initWithFrame:"), rectMake(0, 0, cellW, cellH));
            id base = idx < MCount(gColors) ? MAt(gColors, idx) : NULL;
            if (isKind(base, "NSNull")) base = NULL;
            id bg = cardColorFromBase(base, dark, hasWallpaper, &lum);
            if (!bg) {
                bg = M(CLS("UIColor"), "secondarySystemBackgroundColor");
                if (bg && responds(bg, "colorWithAlphaComponent:"))
                    bg = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        bg, S("colorWithAlphaComponent:"), hasWallpaper ? 0.35 : 0.55);
            }
            MV1(card, "setBackgroundColor:", bg);
            applyGlass(card, cellW, cellH, mode == 2 ? 22 : 18, dark);
            MVB(card, "setClipsToBounds:", YES);
            MVB(card, "setUserInteractionEnabled:", NO);
            MV1(parent, "addSubview:", card);
            MV(card, "release");
        }
        BOOL lightText = lum < 0.35;
        id nameColor = M(CLS("UIColor"), lightText ? "whiteColor" : "blackColor");

        id customIcon = idx < MCount(gCustomIcons) ? MAt(gCustomIcons, idx) : NULL;
        if (isKind(customIcon, "NSNull")) customIcon = NULL;
        id icon = customIcon;
        if (!icon) icon = MAt(gIcons, idx);
        if (isKind(icon, "NSNull")) icon = NULL;
        BOOL iconTop = (mode == 1 || mode == 3); // three / four per row
        CGFloat iconSize = (mode == 0) ? 48 : 44;
        CGFloat iconX = iconTop ? x + (cellW - iconSize) / 2 : x + 12;
        CGFloat iconY = iconTop ? y + 10 : y + (cellH - iconSize) / 2;
        id iconView = M(CLS("UIImageView"), "alloc");
        if (iconView) {
            iconView = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                iconView, S("initWithFrame:"),
                rectMake(iconX - x, iconY - y, iconSize, iconSize));
            if (icon) MV1(iconView, "setImage:", icon);
            else MV1(iconView, "setBackgroundColor:", M(CLS("UIColor"), "systemGray4Color"));
            MVL(iconView, "setContentMode:", 1);
            MVD(M(iconView, "layer"), "setCornerRadius:", mode == 2 ? 14 : 11);
            MVB(iconView, "setClipsToBounds:", YES);
            MVB(iconView, "setUserInteractionEnabled:", NO);
            MV1(parent, "addSubview:", iconView);
            MV(iconView, "release");
        }

        id customName = customNames ? M1(customNames, "objectForKey:", MAt(gFolders, idx)) : NULL;
        id nameText = customName ? customName : MAt(gNames, idx);
        id verText = idx < MCount(gVersions) ? MAt(gVersions, idx) : nsstr("");
        if (iconTop) {
            // three / four per row: name centered under icon, no version
            id nameLabel = M(CLS("UILabel"), "alloc");
            if (nameLabel) {
                nameLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    nameLabel, S("initWithFrame:"),
                    rectMake(4, 58, cellW - 8, 20));
                MV1(nameLabel, "setText:", nameText);
                MVL(nameLabel, "setTextAlignment:", 1);
                if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                    MV1(nameLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("boldSystemFontOfSize:"), 12));
                if (nameColor) MV1(nameLabel, "setTextColor:", nameColor);
                applyTextShadow(nameLabel, lightText);
                MVL(nameLabel, "setNumberOfLines:", 1);
                MVL(nameLabel, "setLineBreakMode:", 4);
                MVB(nameLabel, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", nameLabel);
                MV(nameLabel, "release");
            }
        } else {
            CGFloat textX = x + 12 + iconSize + 10;
            CGFloat pillW = (mode == 2) ? 64 : 0;
            CGFloat textW = cellW - (12 + iconSize + 10) - 8 - (mode == 2 ? pillW + 10 : 0);
            id nameLabel = M(CLS("UILabel"), "alloc");
            if (nameLabel) {
                nameLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    nameLabel, S("initWithFrame:"),
                    rectMake(textX - x, mode == 2 ? 20 : 16, textW, 22));
                MV1(nameLabel, "setText:", nameText);
                if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                    MV1(nameLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("boldSystemFontOfSize:"), mode == 2 ? 17 : 15));
                if (nameColor) MV1(nameLabel, "setTextColor:", nameColor);
                applyTextShadow(nameLabel, lightText);
                MVL(nameLabel, "setNumberOfLines:", 1);
                MVL(nameLabel, "setLineBreakMode:", 4);
                MVB(nameLabel, "setUserInteractionEnabled:", NO);
                MV1(parent, "addSubview:", nameLabel);
                MV(nameLabel, "release");
            }
            id detailText = verText;
            if (mode == 2) {
                id bid = idx < MCount(gBundleIds) ? MAt(gBundleIds, idx) : NULL;
                if (bid && responds(bid, "length") &&
                    ((NSUInteger (*)(id, SEL))objc_msgSend)(bid, S("length")) > 0) {
                    id tmp = M1(verText, "stringByAppendingString:", nsstr(" - "));
                    if (tmp) detailText = M1(tmp, "stringByAppendingString:", bid);
                }
            }
            id verLabel = M(CLS("UILabel"), "alloc");
            if (verLabel) {
                verLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    verLabel, S("initWithFrame:"),
                    rectMake(textX - x, mode == 2 ? 46 : 40, textW, 16));
                MV1(verLabel, "setText:", detailText);
                if (fontCls && responds(fontCls, "systemFontOfSize:"))
                    MV1(verLabel, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        fontCls, S("systemFontOfSize:"), mode == 2 ? 14 : 13));
                // full-strength darker text, no shadow
                id vc = nameColor;
                if (vc && responds(vc, "colorWithAlphaComponent:"))
                    vc = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                        vc, S("colorWithAlphaComponent:"), 1.0);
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
                id pill = M(CLS("UIView"), "alloc");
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
                    MVB(pill, "setClipsToBounds:", YES);
                    MVB(pill, "setUserInteractionEnabled:", NO);
                    MV1(parent, "addSubview:", pill);
                    MV(pill, "release");
                }
                id pillLabel = M(CLS("UILabel"), "alloc");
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

        id btnCls = CLS("UIButton");
        id btn = (btnCls && responds(btnCls, "buttonWithType:"))
            ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(btnCls, S("buttonWithType:"), 0)
            : NULL;
        if (btn) {
            MVRect(btn, "setFrame:", rectMake(0, 0, cellW, cellH));
            MVL(btn, "setTag:", (NSInteger)idx);
            if (responds(btn, "addTarget:action:forControlEvents:"))
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    btn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("appTapped:"), 64);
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
            id lpCls = CLS("UILongPressGestureRecognizer");
            id lp = (!hasLP && lpCls) ? M(lpCls, "alloc") : NULL;
            if (lp && responds(lp, "initWithTarget:action:")) {
                lp = ((id (*)(id, SEL, id, SEL))objc_msgSend)(
                    lp, S("initWithTarget:action:"), gHelper, S("cardLongPressed:"));
                if (lp) {
                    MVD(lp, "setMinimumPressDuration:", 0.5);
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
    gPageCount = pages;
    CGSize cs; cs.width = width * pages; cs.height = height;
    if (responds(gOverlay, "setContentSize:"))
        ((void (*)(id, SEL, CGSize))objc_msgSend)(gOverlay, S("setContentSize:"), cs);
    CGPoint off; off.x = curPage * width; off.y = 0;
    if (responds(gOverlay, "setContentOffset:"))
        ((void (*)(id, SEL, CGPoint))objc_msgSend)(
            gOverlay, S("setContentOffset:"), off);
    gCurrentPage = curPage;
    updatePageIndicator();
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
static id rootVC(void) {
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
    return window ? M(window, "rootViewController") : NULL;
}
static id findTabBarController(id vc, int depth) {
    if (!vc || depth > 6) return NULL;
    if (isKind(vc, "UITabBarController")) return vc;
    id tbc = M(vc, "tabBarController");
    if (tbc) return tbc;
    id children = M(vc, "childViewControllers");
    for (NSUInteger i = 0; i < MCount(children); i++) {
        id found = findTabBarController(MAt(children, i), depth + 1);
        if (found) return found;
    }
    return NULL;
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
static id hostView(void) {
    id root = rootVC();
    id tbc = root ? findTabBarController(root, 0) : NULL;
    if (tbc) {
        id selVC = M(tbc, "selectedViewController");
        // unwrap nav controller to its top VC view
        id top = selVC ? M(selVC, "topViewController") : NULL;
        id v = M(top ? top : selVC, "view");
        if (v) return v;
    }
    return topView();
}
// v11.9 gesture coexistence: plugin gestures must not swallow host /
// other-plugin (multitask, home-gesture) recognizers. Simultaneous
// recognition is allowed (helper delegate), no requireFailure, and
// all plugin recognizers are disabled while a guest is running.
static void setGesturesEnabledIn(id view, BOOL enabled, int depth) {
    if (!view || depth > 14) return;
    id recs = responds(view, "gestureRecognizers")
        ? M(view, "gestureRecognizers") : NULL;
    for (NSUInteger i = 0; i < MCount(recs); i++) {
        id r = MAt(recs, i);
        // only touch recognizers we own (target is our helper) plus
        // scroll-view pan recognizers inside our overlay tree
        if (r) MVB(r, "setEnabled:", enabled);
    }
    id subs = M(view, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++)
        setGesturesEnabledIn(MAt(subs, i), enabled, depth + 1);
}
static void setPluginGesturesEnabled(BOOL enabled) {
    if (gOverlay) {
        setGesturesEnabledIn(gOverlay, enabled, 0);
        MVB(gOverlay, "setScrollEnabled:", enabled);
        MVB(gOverlay, "setUserInteractionEnabled:", enabled);
    }
    if (gSettingsBtn) MVB(gSettingsBtn, "setUserInteractionEnabled:", enabled);
    if (gAddBtn) MVB(gAddBtn, "setUserInteractionEnabled:", enabled);
}
static void hideAllPluginUI(void) {
    // v11.10: hide only; never disable interaction (v11.9 left
    // overlay userInteractionEnabled=NO, swallowing all taps)
    if (gOverlay) MVB(gOverlay, "setHidden:", YES);
    if (gPageControl) MVB(gPageControl, "setHidden:", YES);
    if (gWallView) MVB(gWallView, "setHidden:", YES);
    if (gShadeView) MVB(gShadeView, "setHidden:", YES);
    if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
    if (gSettingsBtn) MVB(gSettingsBtn, "setHidden:", YES);
    if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
    if (gSettingsView) MVB(gSettingsView, "setHidden:", YES);
    if (gMenuView) MVB(gMenuView, "setHidden:", YES);
    if (gGridAddToast) MVB(gGridAddToast, "setHidden:", YES);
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
    for (NSUInteger i = 0; i < MCount(sceneArr); i++) {
        id scene = MAt(sceneArr, i);
        if (!isKind(scene, "UIWindowScene")) continue;
        id windows = M(scene, "windows");
        for (NSUInteger j = 0; j < MCount(windows); j++) {
            id w = MAt(windows, j);
            if (!w || w == mainWindow || MB(w, "isHidden")) continue;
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
static BOOL labelContains(id view, const char *sub) {
    id t = responds(view, "text") ? M(view, "text") : NULL;
    if (!t || !responds(t, "containsString:")) return NO;
    return ((BOOL (*)(id, SEL, id))objc_msgSend)(
        t, S("containsString:"), nsstr(sub));
}
// Hide host multitask residue left over the App page after a guest
// exits: the "no running app" label and the multitask dock bar.
// Only called while grid is on the App page and no guest is up.
static void cleanupResidueIn(id view, int depth, CGFloat winH) {
    if (!view || depth > 12) return;
    if (view == gOverlay || view == gWallView || view == gShadeView ||
        view == gHeaderView || view == gPageControl ||
        view == gSettingsBtn || view == gAddBtn ||
        view == gSettingsView || view == gMenuView) return;
    if (!MB(view, "isHidden")) {
        // "没有正在运行的 App" empty-state label (+ its container)
        if (labelContains(view, "\xe6\xb2\x92\xe6\x9c\x89\xe6\xad\xa3\xe5\x9c\xa8\xe8\xbf\x90\xe8\xa1\x8c")) {
            MVB(view, "setHidden:", YES);
            id sup = M(view, "superview");
            if (sup && MCount(M(sup, "subviews")) <= 3 &&
                !isKind(sup, "UITabBar"))
                MVB(sup, "setHidden:", YES);
            return;
        }
        // multitask dock: class hints, bottom area, not the tab bar
        if ((classNameContains(view, "MultitaskDock") ||
             classNameContains(view, "DockView") ||
             classNameContains(view, "DockBar")) &&
            !isKind(view, "UITabBar")) {
            CGRect f = MRect(view, "frame");
            id sup = M(view, "superview");
            CGRect wf = f;
            if (sup && responds(view, "convertRect:toView:"))
                wf = ((CGRect (*)(id, SEL, CGRect, id))objc_msgSend)(
                    view, S("convertRect:toView:"), f, NULL);
            if (winH <= 0 || wf.origin.y > winH * 0.7) {
                MVB(view, "setHidden:", YES);
                return;
            }
        }
    }
    id subs = M(view, "subviews");
    // snapshot: hiding during walk must not mutate the array we read
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++)
        cleanupResidueIn(MAt(subs, i), depth + 1, winH);
}
static void cleanupHostResidue(id hostView_) {
    id win = hostView_ ? M(hostView_, "window") : NULL;
    CGFloat winH = win ? MRect(win, "bounds").size.height : 0;
    if (win) cleanupResidueIn(win, 0, winH);
    else if (hostView_) cleanupResidueIn(hostView_, 0, winH);
}

// v11 perf: wallpaper decoded once, downscaled to 1200px, cached.
// (Was: full-size PNG decoded from disk on EVERY refresh.)
static id cachedWallpaper(void) {
    if (!gWallLoaded) {
        gWallLoaded = YES;
        id img = loadImageAt(wallpaperPath());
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

// v11.6: custom page indicator — house icon at the fixed home
// screen position (v11.8: user-chosen, default first), dots for
// the rest. Current page highlighted and slightly larger; house
// dims when not on the home screen. No text label (the
// old "副屏 %ld" pill also printed garbage: stringWithFormat: is
// variadic and Darwin arm64 passes variadic args on the stack, so
// calling it through a fixed-arity function pointer read garbage).
static void updatePageIndicator(void) {
    if (!gPageControl) return;
    NSInteger pages = effectivePageCount(); // incl. provisional
    NSInteger cur = gCurrentPage;
    if (cur < 0) cur = 0;
    if (cur > pages - 1) cur = pages - 1;
    gCurrentPage = cur;
    BOOL wall = gWallLoaded && gWallImage != NULL;
    NSInteger home = effectiveHomePage();
    if (home > pages - 1) home = pages - 1;
    if (pages == gIndicatorPages && cur == gIndicatorPage &&
        home == gIndicatorHome &&
        wall == gIndicatorWall && MCount(M(gPageControl, "subviews")) > 0) {
        MVB(gPageControl, "setHidden:", pages <= 1);
        return;
    }
    gIndicatorPages = pages; gIndicatorPage = cur; gIndicatorWall = wall;
    gIndicatorHome = home;
    id subs = M(gPageControl, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    MVB(gPageControl, "setHidden:", pages <= 1);
    if (pages <= 1) return;
    CGRect pf = MRect(gPageControl, "frame");
    // house slot 18 + dot slots, shrunk if many screens
    CGFloat dotSlot = 16;
    if (pages > 1 && pf.size.width > 18 &&
        18 + (pages - 1) * dotSlot > pf.size.width - 32) {
        dotSlot = (pf.size.width - 32 - 18) / (pages - 1);
        if (dotSlot < 6) dotSlot = 6;
    }
    CGFloat totalW = 18 + (pages - 1) * dotSlot;
    CGFloat x = (pf.size.width - totalW) / 2;
    if (x < 0) x = 0;
    id base = wall ? M(CLS("UIColor"), "whiteColor")
                   : M(CLS("UIColor"), "labelColor");
    for (NSInteger i = 0; i < pages; i++) {
        if (i == home) {
            // house icon at the fixed home screen position
            id house = M(CLS("UIImageView"), "alloc");
            if (house) {
                CGFloat hs = (cur == home) ? 17 : 14;
                house = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                    house, S("initWithFrame:"),
                    rectMake(x + (18 - hs) / 2, (20 - hs) / 2, hs, hs));
                id img = symbolImage("house.fill");
                if (!img) img = symbolImage("house");
                if (img) MV1(house, "setImage:", img);
                MVL(house, "setContentMode:", 1); // aspect fit
                if (base) MV1(house, "setTintColor:", base);
                MVD(house, "setAlpha:", cur == home ? 1.0 : 0.35);
                MVB(house, "setUserInteractionEnabled:", NO);
                MV1(gPageControl, "addSubview:", house);
                MV(house, "release");
            }
            x += 18;
            continue;
        }
        CGFloat ds = (i == cur) ? 9 : 7;
        id dot = M(CLS("UIView"), "alloc");
        if (!dot) { x += dotSlot; continue; }
        dot = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            dot, S("initWithFrame:"),
            rectMake(x + (dotSlot - ds) / 2, (20 - ds) / 2, ds, ds));
        id c = base;
        if (c && responds(c, "colorWithAlphaComponent:"))
            c = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                c, S("colorWithAlphaComponent:"), i == cur ? 1.0 : 0.35);
        MV1(dot, "setBackgroundColor:", c);
        MVD(M(dot, "layer"), "setCornerRadius:", ds / 2);
        MVB(dot, "setUserInteractionEnabled:", NO);
        MV1(gPageControl, "addSubview:", dot);
        MV(dot, "release");
        x += dotSlot;
    }
}


// v11.12: only reorder when not already frontmost; unconditional
// bringSubviewToFront on every refresh churns the host hierarchy
// and fights the multitask dock for z-order during guest switches.
static void bringFrontIfNeeded(id parent, id sub) {
    if (!parent || !sub || M(sub, "superview") != parent) return;
    id subs = M(parent, "subviews");
    BOOL seen = NO, hostAbove = NO;
    for (NSUInteger i = 0; i < MCount(subs); i++) {
        id v = MAt(subs, i);
        if (v == sub) { seen = YES; continue; }
        if (!seen || isPluginView(v) || MB(v, "isHidden")) continue;
        // multitask dock / tab bar above the grid is expected
        // coexistence, never fight it for z-order
        if (isKind(v, "UITabBar") || classNameContains(v, "Dock") ||
            classNameContains(v, "Multitask")) continue;
        hostAbove = YES;
    }
    if (hostAbove) MV1(parent, "bringSubviewToFront:", sub);
}
// Called only at install and on user actions / page switch. No timer.
static void refreshInner(void) {
    if (gRefreshing) return;
    // v11.12 zero interference: while a guest is foreground, do
    // NOTHING (no rebuild, no re-front, no host-view writes, no
    // window scan). Grid state is left exactly as-is; it is only
    // restored when the user is back on the App page with no guest
    // window up. A background-kept-alive guest does not block this.
    if (guestForegroundActive()) return;
    gGuestActive = NO;
    gRefreshing = YES;
    NSInteger rawState = pageState();
    if (rawState != -1) gLastKnownState = rawState;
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
    // v11.3/v11.8 home screen: every re-entry to the App page (or
    // reopening the grid) returns to the fixed home page.
    if (state == 1 && gEnabled && !gAddFlowHidden && !gWasOnApps) {
        gForceHomePage = YES;
        // Re-entering the App page: rescan in background so an
        // in-place update done elsewhere (source page / host
        // installer) shows its new version/icon immediately.
        // Old cards stay until scanDone; rebuild only on change.
        rescanAppsOnEntry();
    }
    gWasOnApps = (state == 1 && gEnabled && !gAddFlowHidden);
    // v11.12: guest gate above only SKIPS work (never hides or
    // disables), so a false positive can at worst delay a refresh
    // until the next App-page appearance -- taps stay alive.
    if (gAddFlowHidden && rawState == 0) {
        // Switched to another tab: add flow is over/abandoned. Clear
        // the temp-hide so returning to App shows the grid again
        // without toggling the grid switch off/on.
        gAddFlowHidden = NO;
        gAddFlowSeenPresented = NO;
        gAddFlowQuietChecks = 0;
    }
    if (gAddFlowHidden) { // add flow: original page exposed, settings only
        scheduleAddFlowCheck();
        if (gOverlay) MVB(gOverlay, "setHidden:", YES);
        if (gPageControl) MVB(gPageControl, "setHidden:", YES);
            if (gWallView) MVB(gWallView, "setHidden:", YES);
        if (gShadeView) MVB(gShadeView, "setHidden:", YES);
        if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
        if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
        id v = hostView();
        if (v && gSettingsBtn) {
            CGRect b = MRect(v, "bounds");
            if (M(gSettingsBtn, "superview") != v) {
                MV(gSettingsBtn, "removeFromSuperview");
                MV1(v, "addSubview:", gSettingsBtn);
            }
            MVRect(gSettingsBtn, "setFrame:",
                   rectMake(b.size.width / 2 + 20, safeTopOf(v) + 6, 44, 44));
            MVB(gSettingsBtn, "setHidden:", NO);
            MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
            bringFrontIfNeeded(v, gSettingsBtn);
        }
        gRefreshing = NO;
        return;
    }
    if (state == 0) { // other tab: hide everything, page stays usable
        hideAllPluginUI();
        gRefreshing = NO;
        return;
    }
    id view = hostView();
    if (!view) { gRefreshing = NO; return; }
    CGRect bounds = MRect(view, "bounds");
    if (bounds.size.width <= 0 || bounds.size.height <= 0) { gRefreshing = NO; return; }
    CGFloat safeTop = safeTopOf(view);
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
            if (responds(gSettingsBtn, "addTarget:action:forControlEvents:"))
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gSettingsBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("settingsTapped:"), 64);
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
            setBtnIcon(gAddBtn, "plus", "+");
            if (responds(gAddBtn, "addTarget:action:forControlEvents:"))
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    gAddBtn, S("addTarget:action:forControlEvents:"),
                    gHelper, S("addTapped:"), 64);
        }
    }

    if (gEnabled && state == 1) {
        // v8: overlay covers the WHOLE screen top to bottom, including
        // the tab bar area. Turning grid mode off in the settings panel
        // hides it and restores the original interface.
        CGRect of = rectMake(0, 0, bounds.size.width, bounds.size.height);
        if (!gOverlay) {
            gOverlay = M(CLS("UIScrollView"), "alloc");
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
                MVB(gOverlay, "setDirectionalLockEnabled:", YES);
                if (responds(gOverlay, "setDelegate:"))
                    MV1(gOverlay, "setDelegate:", gHelper);
                // v11.5: paint placeholder color at creation, before
                // any unhide, so first frame is never black/blank
                MV1(gOverlay, "setBackgroundColor:",
                    placeholderColor(isDarkMode(view)));
            }
        }
        if (gOverlay) {
            // v11.5 black-flash fix: opaque+clearColor renders BLACK.
            // Opaque only when we paint a solid placeholder/system
            // color; over wallpaper the overlay must be non-opaque.
            BOOL wallFile = fileExists(wallpaperPath());
            // v11.18: decode wallpaper (and cache its average)
            // BEFORE computing the placeholder, so even the very
            // first cover is wallpaper-colored, never light/black
            id wallImg = cachedWallpaper();
            id phColor = placeholderColor(isDarkMode(view));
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
            MVB(gOverlay, "setDirectionalLockEnabled:", YES);
            if (wallImg) {
                if (!gWallView) {
                    gWallView = M(CLS("UIImageView"), "alloc");
                    if (gWallView) gWallView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gWallView, S("initWithFrame:"), of));
                }
                if (gWallView) {
                    if (phColor) MV1(gWallView, "setBackgroundColor:", phColor);
                    MV1(gWallView, "setImage:", wallImg);
                    MVL(gWallView, "setContentMode:", 2); // aspect fill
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
                // dim shade over wallpaper for card readability
                if (!gShadeView) {
                    gShadeView = M(CLS("UIView"), "alloc");
                    if (gShadeView) gShadeView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gShadeView, S("initWithFrame:"), of));
                }
                if (gShadeView) {
                    id shade = NULL;
                    if (CLS("UIColor") && responds(CLS("UIColor"), "colorWithRed:green:blue:alpha:"))
                        shade = ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)(
                            CLS("UIColor"), S("colorWithRed:green:blue:alpha:"), 0, 0, 0, 0.12); // v11.5 lighter shade
                    MV1(gShadeView, "setBackgroundColor:", shade);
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
                MVB(gOverlay, "setOpaque:", YES);
                MV1(gOverlay, "setBackgroundColor:",
                    wallFile && phColor ? phColor
                        : placeholderColor(isDarkMode(view)));
            }
            if (M(gOverlay, "superview") != view) {
                MV(gOverlay, "removeFromSuperview");
                MV1(view, "addSubview:", gOverlay);
            }
            if (!rectEqual(MRect(gOverlay, "frame"), of))
                MVRect(gOverlay, "setFrame:", of);
            MVB(gOverlay, "setHidden:", NO);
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
                gBuiltDark != isDarkMode(view) ||
                gBuiltLayout != gLayoutMode ||
                gBuiltWall != (wallImg != NULL) ||
                gBuiltBottomArea != gBottomArea ||
                gBuiltHeaderH != gHeaderHeight)
                buildGrid(bounds.size.width, bounds.size.height);
            // v11.18.1: do not consume the home-page定位 flag before
            // the async scan finishes. On cold entry gPages is still
            // nil, realPageCount()==1, so effectiveHomePage() clamped
            // the chosen home screen to page 0 and the flag was cleared;
            // scanDone's refresh then kept page 0 (first screen, not
            // the chosen home). Keep the flag until pages are known;
            // scanDoneCallback refreshes and lands on the home page.
            if (gForceHomePage && !gDragging && gPages &&
                gScanState == 2) {
                NSInteger home = effectiveHomePage();
                CGPoint homeOff;
                homeOff.x = home * bounds.size.width; homeOff.y = 0;
                if (responds(gOverlay, "setContentOffset:"))
                    ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                        gOverlay, S("setContentOffset:"), homeOff);
                gCurrentPage = home;
                // v11.13: entry also resets vertical scroll, so the
                // first row is fully visible instead of resuming a
                // half-clipped row from the last visit/rebuild.
                for (NSUInteger pi = 0; pi < MCount(gPageViews); pi++) {
                    id pv = MAt(gPageViews, pi);
                    hideScrollIndicators(pv);
                    if (pv && responds(pv, "setContentOffset:")) {
                        CGPoint topOff; topOff.x = 0; topOff.y = 0;
                        ((void (*)(id, SEL, CGPoint))objc_msgSend)(
                            pv, S("setContentOffset:"), topOff);
                    }
                }
                updatePageIndicator();
                gForceHomePage = NO;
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
                    id title = M(CLS("UILabel"), "alloc");
                    if (title) {
                        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                            title, S("initWithFrame:"),
                            rectMake(16, 0, 200, 40));
                        MVL(title, "setTag:", 9001);
                        MV1(title, "setText:", nsstr("App"));
                        MVL(title, "setTextAlignment:", 1); // centered
                        id fontCls = CLS("UIFont");
                        if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                            MV1(title, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                                fontCls, S("boldSystemFontOfSize:"), 28));
                        MV1(gHeaderView, "addSubview:", title);
                        MV(title, "release");
                    }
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
                id title = responds(gHeaderView, "viewWithTag:")
                    ? ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                        gHeaderView, S("viewWithTag:"), 9001) : NULL;
                if (title) {
                    MVRect(title, "setFrame:",
                           rectMake((bounds.size.width - 200) / 2, safeTop + 6, 200, 36));
                    MV1(title, "setTextColor:",
                        wallImg ? M(CLS("UIColor"), "blackColor")
                                : M(CLS("UIColor"), "labelColor"));
                    applyTextShadow(title, wallImg != NULL);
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
                MVB(gSettingsBtn, "setHidden:", NO);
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
                MVB(gAddBtn, "setHidden:", NO);
                bringFrontIfNeeded(view, gAddBtn);
            }
            // v11.6: custom house+dots indicator above tab bar
            if (!gPageControl) {
                gPageControl = M(CLS("UIView"), "alloc");
                if (gPageControl) {
                    gPageControl = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
                        gPageControl, S("initWithFrame:"),
                        rectMake(0, bounds.size.height - gBottomArea + 14, bounds.size.width, 20)));
                    MVB(gPageControl, "setUserInteractionEnabled:", NO);
                    MV1(gPageControl, "setBackgroundColor:",
                        M(CLS("UIColor"), "clearColor"));
                }
            }
            if (gPageControl) {
                if (M(gPageControl, "superview") != view) {
                    MV(gPageControl, "removeFromSuperview");
                    MV1(view, "addSubview:", gPageControl);
                }
                CGRect pf = rectMake(0, bounds.size.height - gBottomArea + 14,
                                     bounds.size.width, 20);
                if (!rectEqual(MRect(gPageControl, "frame"), pf)) {
                    MVRect(gPageControl, "setFrame:", pf);
                    gIndicatorPages = -1; // recenter dots on new width
                }
                // current page from overlay offset (home reset sets 0),
                // clamped to a valid page
                if (gOverlay && bounds.size.width > 0) {
                    NSInteger pg = (NSInteger)((MRect(gOverlay, "bounds").origin.x /
                                                bounds.size.width) + 0.5);
                    if (pg < 0) pg = 0;
                    if (pg > effectivePageCount() - 1) pg = effectivePageCount() - 1;
                    gCurrentPage = pg;
                }
                updatePageIndicator();
                bringFrontIfNeeded(view, gPageControl);
            }
            if (gSettingsView && !MB(gSettingsView, "isHidden"))
                bringFrontIfNeeded(view, gSettingsView);
            if (gMenuView && !MB(gMenuView, "isHidden"))
                bringFrontIfNeeded(view, gMenuView);
            if (gGridAddToast && !MB(gGridAddToast, "isHidden"))
                bringFrontIfNeeded(view, gGridAddToast);
            // v11.10: residue cleanup / gesture re-enable removed
        }
    } else {
        // grid off (or unknown page): hide overlay, keep only the small
        // settings entry at top, clear of host corner buttons.
        if (gOverlay) MVB(gOverlay, "setHidden:", YES);
        if (gPageControl) MVB(gPageControl, "setHidden:", YES);
            if (gWallView) MVB(gWallView, "setHidden:", YES);
        if (gShadeView) MVB(gShadeView, "setHidden:", YES);
        if (gHeaderView) MVB(gHeaderView, "setHidden:", YES);
        if (gAddBtn) MVB(gAddBtn, "setHidden:", YES);
        if (gSettingsBtn) {
            if (M(gSettingsBtn, "superview") != view) {
                MV(gSettingsBtn, "removeFromSuperview");
                MV1(view, "addSubview:", gSettingsBtn);
            }
            CGRect sf = rectMake(bounds.size.width / 2 + 20, safeTop + 6, 44, 44);
            if (!rectEqual(MRect(gSettingsBtn, "frame"), sf))
                MVRect(gSettingsBtn, "setFrame:", sf);
            MVB(gSettingsBtn, "setHidden:", NO);
            MVB(gSettingsBtn, "setUserInteractionEnabled:", YES);
            bringFrontIfNeeded(view, gSettingsBtn);
        }
    }
    gRefreshing = NO;
}


// v11.4: no implicit animations on show/hide/reorder (fade = flash)
static void refresh(void) {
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
}

// ---- v6: page-switch sensing via swizzle (no timer polling) ----
static IMP origViewDidAppear = NULL;
static IMP origViewWillAppear = NULL;
static IMP origSetSelectedIndex = NULL;
static IMP origTabBarSetSelectedItem = NULL;
static IMP origSetSelectedVC = NULL;
static IMP origViewDidLayout = NULL;
static IMP origWillTransition = NULL;
static void refreshCallback(void *ctx) { (void)ctx; refresh(); }
static void scheduleRefresh(void) {
    dispatch_async_f(&_dispatch_main_q, NULL, refreshCallback);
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
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("addFlowRescan:"), NULL, 2.0);
}
static void scheduleAddFlowCheck(void) {
    if (!gAddFlowHidden || gAddFlowCheckScheduled || !gHelper) return;
    if (!responds(gHelper, "performSelector:withObject:afterDelay:")) return;
    gAddFlowCheckScheduled = YES;
    ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
        gHelper, S("performSelector:withObject:afterDelay:"),
        S("addFlowCheck:"), NULL, 0.4);
}
static void helperAddFlowRescan(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gEnabled || gAddFlowHidden) return;
    if (pageState() == 1 && !guestForegroundActive()) {
        rescanApps(); // in-place replace: count same, version new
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
    if (gGuestActive && isSelectedTabVC(vc)) gGuestReturnReady = YES;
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
    refresh();
}
static void hookViewDidAppear(id self, SEL cmd, BOOL animated) {
    if (origViewDidAppear)
        ((void (*)(id, SEL, BOOL))origViewDidAppear)(self, cmd, animated);
    if (!isHostTabVC(self)) return; // guest VC: zero interference
    // v11.4: synchronous (was dispatch_async = one exposed frame)
    appearedCallback(retain(self));
}
static void hookViewWillAppear(id self, SEL cmd, BOOL animated) {
    if (origViewWillAppear)
        ((void (*)(id, SEL, BOOL))origViewWillAppear)(self, cmd, animated);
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
static void hookSetSelectedIndex(id self, SEL cmd, NSUInteger idx) {
    if (origSetSelectedIndex)
        ((void (*)(id, SEL, NSUInteger))origSetSelectedIndex)(self, cmd, idx);
    refresh(); // v11.4 synchronous, no exposed frame
}
static void hookSetSelectedVC(id self, SEL cmd, id vc) {
    if (origSetSelectedVC)
        ((void (*)(id, SEL, id))origSetSelectedVC)(self, cmd, vc);
    refresh();
}
static void hookTabBarSetSelectedItem(id self, SEL cmd, id item) {
    if (origTabBarSetSelectedItem)
        ((void (*)(id, SEL, id))origTabBarSetSelectedItem)(self, cmd, item);
    refresh(); // v11.4 synchronous
}
// v11.12: layout hook is now rotation-only and host-only. Removed:
// 0.5s coexist window scans, hidden-overlay recovery refreshes and
// bringToFront z-order re-assertion -- all fired during guest
// foreground/background switches and fought the multitask dock.
static void hookViewDidLayout(id self, SEL cmd) {
    if (origViewDidLayout)
        ((void (*)(id, SEL))origViewDidLayout)(self, cmd);
    if (!gEnabled || gAddFlowHidden || gRefreshing || !gOverlay) return;
    if (MB(gOverlay, "isHidden")) return;
    if (!isHostTabVC(self)) return; // guest layout: do nothing
    id view = M(self, "view");
    if (!view || M(gOverlay, "superview") != view) return;
    if (guestForegroundActive()) return;
    // rotation: bounds changed -> full relayout at new size
    CGRect vb = MRect(view, "bounds");
    if (vb.size.width > 0 && vb.size.height > 0 && gGridBuilt &&
        (vb.size.width != gBuiltWidth || vb.size.height != gBuiltHeight)) {
        if (gDragging) dragEnd(YES);
        if (gSettingsView) MVB(gSettingsView, "setHidden:", YES);
        if (gMenuView) MVB(gMenuView, "setHidden:", YES);
        gIndicatorPages = -1;
        refresh();
    }
}
// v11.6 rotation: cancel drag up front, relayout once the new
// size has landed (layout hook above also catches the change).
static void hookWillTransition(id self, SEL cmd, CGSize size, id coordinator) {
    if (origWillTransition)
        ((void (*)(id, SEL, CGSize, id))origWillTransition)(self, cmd, size, coordinator);
    if (!gEnabled || gAddFlowHidden) return;
    if (!isHostTabVC(self)) return; // guest rotation: do nothing
    if (gDragging) dragEnd(YES);
    if (gSettingsView) MVB(gSettingsView, "setHidden:", YES);
    if (gMenuView) MVB(gMenuView, "setHidden:", YES);
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("installGrid:"), NULL, 0.45);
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
}

// ---- plugin-view identification ----
static BOOL isPluginView(id v) {
    return v && (v == gOverlay || v == gPageControl || v == gWallView || v == gShadeView ||
                 v == gHeaderView || v == gSettingsBtn || v == gAddBtn ||
                 v == gSettingsView || v == gMenuView ||
                 v == gGridAddToast);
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
static id gGAWorkDir = NULL, gGAIPA = NULL, gGATarget = NULL;
static id gGABackup = NULL, gGAName = NULL, gGABundle = NULL;
static id gGAVersion = NULL;
static NSInteger gGAPollCount = 0;
static NSInteger gGAStage = 0; // 1 signing, 2 notify fallback
static double gGAStart = 0;
static id gGAInitialVersion = NULL;
static NSUInteger gGAInitialCount = 0;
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
    if (M(gGridAddToast, "superview") != view) {
        MV(gGridAddToast, "removeFromSuperview");
        MV1(view, "addSubview:", gGridAddToast);
    }
    MVB(gGridAddToast, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gGridAddToast);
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
    if (gen == gGridAddToastGen && gGridAddToast)
        MVB(gGridAddToast, "setHidden:", YES);
}
static void gaToastMain(void *ctx) {
    id job = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id secs = gaDictGet(job, "secs");
    double seconds = (secs && responds(secs, "doubleValue"))
        ? ((double (*)(id, SEL))objc_msgSend)(secs, S("doubleValue")) : 0;
    gaShowToast(gaDictGet(job, "text"), seconds);
    if (job) MV(job, "release");
    if (pool) MV(pool, "release");
}
static void gaToastAsync(id text, double seconds) {
    id job = M(CLS("NSMutableDictionary"), "dictionary");
    if (!job || !text) return;
    ((void (*)(id, SEL, id, id))objc_msgSend)(job,
        S("setObject:forKey:"), text, nsstr("text"));
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithDouble:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(job,
            S("setObject:forKey:"),
            ((id (*)(id, SEL, double))objc_msgSend)(
                numCls, S("numberWithDouble:"), seconds),
            nsstr("secs"));
    dispatch_async_f(&_dispatch_main_q, retain(job), gaToastMain);
}
static void gaCleanupWork(void) {
    if (gGAWorkDir) gaRemove(gGAWorkDir);
}
static void gaFailMain(void *ctx) {
    id reason = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    gGridAddBusy = NO;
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
    if (gGABackup) gaRemove(gGABackup);
    gaCleanupWork();
    gGridAddBusy = NO;
    id name = gGAName ? gGAName : nsstr("");
    gaShowToast(gaAppend(nsstr("安装完成："), name), 3.5);
    // Grid never hid; just rescan so the new app appears in place.
    rescanApps();
    refresh();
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
// Global blocks (no captures; one install at a time).
typedef struct { void *isa; int flags; int reserved; void *invoke;
                 void *descriptor; } GABlock;
static struct { unsigned long reserved; unsigned long size; }
    gGABlockDesc = {0, sizeof(GABlock)};
static GABlock gGASignBlock, gGAProgressBlock;
static id gaMakeBlock(void *invoke, GABlock *storage) {
    storage->isa = dlsym((void *)-2, "_NSConcreteGlobalBlock");
    storage->flags = 1 << 28; // BLOCK_IS_GLOBAL
    storage->reserved = 0;
    storage->invoke = invoke;
    storage->descriptor = &gGABlockDesc;
    return storage->isa ? (id)storage : NULL;
}
static void gaSignDoneMain(void *ctx) {
    id job = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    BOOL success = MB(gaDictGet(job, "success"), "boolValue");
    id error = gaDictGet(job, "error");
    if (success) {
        gaSucceedMain(NULL);
    } else {
        gaRollback();
        id msg = nsstr("签名失败，已回滚到旧版本。");
        if (error && gaLen(error) > 0)
            msg = gaAppend(gaAppend(msg, nsstr("\n")), error);
        gGridAddBusy = NO;
        gaCleanupWork();
        gaShowToast(msg, 6.0);
    }
    if (job) MV(job, "release");
    if (pool) MV(pool, "release");
}
static void gaSignInvoke(void *block, BOOL success, id error) {
    (void)block;
    id job = M(CLS("NSMutableDictionary"), "dictionary");
    id numCls = CLS("NSNumber");
    if (job && numCls && responds(numCls, "numberWithBool:"))
        ((void (*)(id, SEL, id, id))objc_msgSend)(job,
            S("setObject:forKey:"),
            ((id (*)(id, SEL, BOOL))objc_msgSend)(
                numCls, S("numberWithBool:"), success),
            nsstr("success"));
    id errStr = gaStr(error);
    if (!errStr && error) errStr = gaStr(M(error, "localizedDescription"));
    if (job && errStr)
        ((void (*)(id, SEL, id, id))objc_msgSend)(job,
            S("setObject:forKey:"), errStr, nsstr("error"));
    dispatch_async_f(&_dispatch_main_q, retain(job), gaSignDoneMain);
}
static void gaProgressInvoke(void *block, id progress) {
    (void)block; (void)progress; // toast already shows installing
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
static id gaSanitizeStem(id bundle) {
    const char *s = gaUTF8(bundle);
    if (!s || !s[0]) return nsstr("App");
    char buf[256]; int n = 0;
    for (int i = 0; s[i] && n < 200; i++) {
        char c = s[i];
        BOOL ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        buf[n++] = ok ? c : '_';
    }
    buf[n] = 0;
    while (n > 0 && buf[0] == '.') {
        for (int i = 0; i < n; i++) buf[i] = buf[i + 1];
        n--;
    }
    return n ? nsstr(buf) : nsstr("App");
}
static void gaFallbackMain(void *ctx);
static void gaSchedulePollMain(void *ctx) {
    (void)ctx;
    if (gHelper && responds(gHelper, "performSelector:withObject:afterDelay:"))
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
            gHelper, S("performSelector:withObject:afterDelay:"),
            S("gridAddPoll:"), NULL, 5.0);
}
static void gaInstallWork(void) {
    // Background thread; IPA already copied to gGAIPA.
    typedef int (*ExtractFn)(id, id, id);
    ExtractFn extractFn = (ExtractFn)dlsym((void *)-2, "extract");
    id appInfoCls = CLS("LCAppInfo");
    BOOL hostOK = extractFn && appInfoCls &&
        gaClsHasInst(appInfoCls, "initWithBundlePath:") &&
        gaClsHasInst(appInfoCls,
            "patchExecAndSignIfNeedWithCompletionHandler:progressHandler:forceSign:");
    if (!hostOK) {
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    id unpackDir = gaJoin(gGAWorkDir, "Unpack");
    gaMakeDir(unpackDir);
    id progressCls = CLS("NSProgress");
    id progress = (progressCls &&
                   responds(progressCls, "discreteProgressWithTotalUnitCount:"))
        ? ((id (*)(id, SEL, long long))objc_msgSend)(progressCls,
            S("discreteProgressWithTotalUnitCount:"), 100) : NULL;
    int rc = extractFn(gGAIPA, unpackDir, progress);
    id payload = gaJoin(unpackDir, "Payload");
    id entries = dirEntries(payload);
    id appName = NULL;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (hasSuffix(e, ".app")) { appName = e; break; }
    }
    if (rc != 0 || !appName) {
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    id staged = M1(payload, "stringByAppendingPathComponent:", appName);
    id fm = gaFM();
    id attrs = (fm && responds(fm, "attributesOfItemAtPath:error:"))
        ? ((id (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("attributesOfItemAtPath:error:"), staged, NULL) : NULL;
    if (strEq(gaStr(gaDictGet(attrs, "NSFileType")),
              "NSFileTypeSymbolicLink")) {
        gaFailAsync(nsstr("安装失败：IPA 内是符号链接。"));
        return;
    }
    id info = gaPlist(gaJoin(staged, "Info.plist"));
    id bundle = gaStr(gaDictGet(info, "CFBundleIdentifier"));
    id execName = gaStr(gaDictGet(info, "CFBundleExecutable"));
    BOOL execOK = execName && gaLen(execName) > 0 &&
        !strEq(execName, ".") && !strEq(execName, "..") &&
        !(responds(execName, "containsString:") &&
          ((BOOL (*)(id, SEL, id))objc_msgSend)(execName,
              S("containsString:"), nsstr("/")));
    if (!info || !bundle || !execOK) {
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    gaSetGlobal(&gGABundle, bundle);
    id disp = gaStr(gaDictGet(info, "CFBundleDisplayName"));
    if (!disp) disp = gaStr(gaDictGet(info, "CFBundleName"));
    if (disp) gaSetGlobal(&gGAName, disp);
    id ver = gaStr(gaDictGet(info, "CFBundleShortVersionString"));
    if (!ver) ver = gaStr(gaDictGet(info, "CFBundleVersion"));
    if (ver) gaSetGlobal(&gGAVersion, ver);
    gaToastAsync(gaAppend(nsstr("正在后台安装："),
                          gGAName ? gGAName : bundle), 0);
    id oldInfo = NULL, oldVer = NULL;
    id target = gaFindExisting(bundle, &oldInfo, &oldVer);
    if (!target) {
        id appsDir = appsDirPath();
        gaMakeDir(appsDir);
        id folder = gaAppend(gaSanitizeStem(bundle), nsstr(".app"));
        target = M1(appsDir, "stringByAppendingPathComponent:", folder);
        if (fileExists(target)) {
            folder = gaAppend(gaAppend(gaSanitizeStem(bundle), nsstr("_")),
                              gaLL((long long)nowSeconds()));
            folder = gaAppend(folder, nsstr(".app"));
            target = M1(appsDir, "stringByAppendingPathComponent:", folder);
        }
    }
    gaSetGlobal(&gGATarget, target);
    id backup = gaAppend(gaAppend(target, nsstr(".lcga-backup-")),
                         gaLL((long long)nowSeconds()));
    gaSetGlobal(&gGABackup, backup);
    BOOL hadOld = fileExists(target);
    if (hadOld && !gaMove(target, backup)) {
        gaFailAsync(nsstr("安装失败：旧版本无法移动（可能正在运行）。"));
        return;
    }
    if (!gaMove(staged, target)) {
        if (hadOld) gaMove(backup, target);
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    // Preserve old settings/dataUUID/containers; reset patch
    // revision so the new executable gets patched + signed.
    id merged = M(CLS("NSMutableDictionary"), "dictionary");
    if (oldInfo && merged) {
        id keys = M(oldInfo, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            if (strEq(k, "LCPatchRevision") ||
                strEq(k, "LCExpirationDate") || strEq(k, "LCTeamId"))
                continue;
            id v = M1(oldInfo, "objectForKey:", k);
            if (v && k) ((void (*)(id, SEL, id, id))objc_msgSend)(merged,
                S("setObject:forKey:"), v, k);
        }
    }
    if (merged && responds(merged, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(merged,
            S("writeToFile:atomically:"),
            gaJoin(target, "LCAppInfo.plist"), YES);
    id appInfo = ((id (*)(id, SEL, id))objc_msgSend)(
        M(appInfoCls, "alloc"), S("initWithBundlePath:"), target);
    if (!appInfo) {
        gaRollback();
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    MV1(appInfo, "setRelativeBundlePath:", M(target, "lastPathComponent"));
    if (responds(appInfo, "setInstallationDate:"))
        MV1(appInfo, "setInstallationDate:", M(CLS("NSDate"), "date"));
    if (!hadOld && responds(appInfo, "setSpoofSDKVersion:"))
        MVB(appInfo, "setSpoofSDKVersion:", YES);
    MV(appInfo, "save");
    id completion = gaMakeBlock((void *)gaSignInvoke, &gGASignBlock);
    id progBlock = gaMakeBlock((void *)gaProgressInvoke, &gGAProgressBlock);
    if (!completion) {
        gaRollback();
        dispatch_async_f(&_dispatch_main_q, NULL, gaFallbackMain);
        return;
    }
    retain(appInfo); // leak one small object; signer is async
    gGAStage = 1; gGAStart = nowSeconds();
    dispatch_async_f(&_dispatch_main_q, NULL, gaSchedulePollMain);
    ((void (*)(id, SEL, id, id, BOOL))objc_msgSend)(appInfo,
        S("patchExecAndSignIfNeedWithCompletionHandler:progressHandler:forceSign:"),
        completion, progBlock, NO);
}
static void helperGridAddPoll(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (!gGridAddBusy) return;
    if (gGAStage == 1) { // signing: only the timeout matters
        if (nowSeconds() - gGAStart > 900) {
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
    id ver = NULL;
    id found = gGABundle ? gaFindExisting(gGABundle, NULL, &ver) : NULL;
    BOOL done = NO;
    if (found && gGAVersion && ver && strEq(ver, gaUTF8(gGAVersion)))
        done = YES;
    else if (found && ver && gGAInitialVersion &&
             !strEq(ver, gaUTF8(gGAInitialVersion)))
        done = YES;
    else if (MCount(gFolders) != gGAInitialCount && appsCountChanged())
        done = YES;
    else if (!gGABundle && appsCountChanged())
        done = YES;
    if (done) { gaSucceedMain(NULL); return; }
    if (++gGAPollCount > 150) { // ~300s
        gGridAddBusy = NO;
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
    ((void (*)(id, SEL, id, id))objc_msgSend)(center,
        S("postNotificationName:object:"),
        nsstr("InstallAppNotification"), obj);
    gaShowToast(gaAppend(nsstr("正在后台安装："),
                         gGAName ? gGAName : nsstr("")), 0);
    gGAStage = 2;
    gGAPollCount = 0;
    gGAInitialCount = MCount(gFolders);
    id initVer = NULL;
    if (gGABundle) gaFindExisting(gGABundle, NULL, &initVer);
    gaSetGlobal(&gGAInitialVersion, initVer);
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
    gaInstallWork();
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
    // In-grid add: picker over the grid, silent host install,
    // grid never hides and the original page is never shown.
    presentGridAddPicker();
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
static void helperLifecycle(id self, SEL cmd, id note) {
    (void)self; (void)cmd;
    id name = note ? M(note, "name") : NULL;
    const char *n = name ? ((const char *(*)(id, SEL))objc_msgSend)(
        name, S("UTF8String")) : NULL;
    BOOL active = n && (strstr(n, "DidBecomeActive") ||
                        strstr(n, "SceneDidActivate"));
    if (!active) return; // resign/background: zero interference
    // v11.12: becoming active may mean the GUEST came forward, not
    // the host. Only restore when clearly back on the App page
    // with no guest window foreground; no delayed install spam.
    if (gAddFlowHidden) scheduleAddFlowCheck();
    if (pageState() == 1 && !guestForegroundActive()) {
        rescanAppsOnEntry(); // update may have finished meanwhile
        refresh();
    }
}
static void helperScrollDidScroll(id self, SEL cmd, id scrollView) {
    (void)self; (void)cmd;
    if (scrollView != gOverlay) return;
    CGRect b = MRect(scrollView, "bounds");
    if (b.size.width <= 0) return;
    NSInteger page = (NSInteger)((b.origin.x / b.size.width) + 0.5);
    if (page < 0) page = 0;
    if (page > effectivePageCount() - 1) page = effectivePageCount() - 1;
    if (page != gCurrentPage) { gCurrentPage = page; updatePageIndicator(); }
}
static void helperAppTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (nowSeconds() < gSuppressTapUntil) return; // release after long-press
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if (tag < 0 || (NSUInteger)tag >= MCount(gFolders)) return;
    id folder = MAt(gFolders, (NSUInteger)tag);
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
    gGuestLaunchTime = nowSeconds();
}

// ---- v5: long-press menu / rename / icon / wallpaper (custom panels,
// no UIAlertAction blocks needed in pure C) ----
static void hideMenu(void) {
    if (gMenuView) MVB(gMenuView, "setHidden:", YES);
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
    if (responds(btn, "addTarget:action:forControlEvents:"))
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper, S(action), 64);
    MV1(parent, "addSubview:", btn);
    return btn;
}
static void showPanel(NSInteger panelMode) { // 0 menu, 1 rename,
    // 2 confirm uninstall, 3 confirm reset-data (edit switch only)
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

    CGFloat pw = 280;
    CGFloat ph = panelMode == 1 ? 190 : (panelMode == 0 ? 322 : 232);
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    if (py < 8) py = 8;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    MV1(panel, "setBackgroundColor:", M(CLS("UIColor"), "systemBackgroundColor"));
    MVD(M(panel, "layer"), "setCornerRadius:", 18);
    MVB(panel, "setClipsToBounds:", YES);
    MV1(gMenuView, "addSubview:", panel);
    MV(panel, "release");

    id title = M(CLS("UILabel"), "alloc");
    if (title) {
        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            title, S("initWithFrame:"), rectMake(16, 14, pw - 32, 24));
        id nm = (gSelected >= 0 && (NSUInteger)gSelected < MCount(gNames))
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
            id custom = loadCustomNames();
            id cur = NULL;
            if (gSelected >= 0 && (NSUInteger)gSelected < MCount(gFolders)) {
                cur = custom ? M1(custom, "objectForKey:", MAt(gFolders, (NSUInteger)gSelected)) : NULL;
                if (!cur) cur = MAt(gNames, (NSUInteger)gSelected);
            }
            MV1(field, "setText:", cur);
            MV1(panel, "addSubview:", field);
            gRenameField = field; // owned by panel hierarchy
            MV(field, "becomeFirstResponder");
        }
        makePanelButton(panel, "\xe4\xbf\x9d\xe5\xad\x98", rectMake(16, 116, 118, 44), "renameSave:");
        makePanelButton(panel, "\xe5\x8f\x96\xe6\xb6\x88", rectMake(146, 116, 118, 44), "menuCancel:");
    } else if (panelMode == 0) {
        // edit-switch long-press menu: rename / icon / reset data
        // (back to just-installed state) / uninstall / cancel
        makePanelButton(panel, "改名称", rectMake(16, 54, pw - 32, 44), "menuRename:");
        makePanelButton(panel, "改图标", rectMake(16, 106, pw - 32, 44), "menuIcon:");
        makePanelButton(panel, "恢复数据", rectMake(16, 158, pw - 32, 44), "menuResetData:");
        id delBtn = makePanelButton(panel, "卸载", rectMake(16, 210, pw - 32, 44), "menuUninstall:");
        if (delBtn && responds(delBtn, "setTitleColor:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                delBtn, S("setTitleColor:forState:"),
                M(CLS("UIColor"), "systemRedColor"), 0);
        makePanelButton(panel, "取消", rectMake(16, 262, pw - 32, 44), "menuCancel:");
    } else {
        // confirm panel (2 uninstall / 3 reset data)
        id msg = M(CLS("UILabel"), "alloc");
        if (msg) {
            msg = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                msg, S("initWithFrame:"), rectMake(20, 48, pw - 40, 76));
            MV1(msg, "setText:", nsstr(panelMode == 2
                ? "将删除该应用及其全部数据，此操作不可恢复。"
                : "将清空该应用的全部数据，恢复到刚安装状态，应用本身保留。此操作不可恢复。"));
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
            panelMode == 2 ? "卸载" : "恢复数据",
            rectMake(16, 140, 118, 44),
            panelMode == 2 ? "uninstallConfirm:" : "resetDataConfirm:");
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
    MVB(gMenuView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gMenuView);
}
static void presentPicker(void) {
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
// ---- v7: single settings panel ----
static void hideSettings(void) {
    if (gSettingsView) MVB(gSettingsView, "setHidden:", YES);
}
static void addRowIcon(id panel, const char *symbol, CGFloat y) {
    id img = symbolImage(symbol);
    if (!img) return;
    id iv = M(CLS("UIImageView"), "alloc");
    if (!iv) return;
    iv = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        iv, S("initWithFrame:"), rectMake(16, y + 5, 22, 22));
    MV1(iv, "setImage:", img);
    MVL(iv, "setContentMode:", 1);
    MV1(iv, "setTintColor:", M(CLS("UIColor"), "labelColor"));
    MV1(panel, "addSubview:", iv);
    MV(iv, "release");
}
static void showSettingsPanel(void) {
    id view = hostView();
    if (!view) view = topView();
    if (!view) return;
    CGRect bounds = MRect(view, "bounds");
    if (!gSettingsView) {
        gSettingsView = M(CLS("UIView"), "alloc");
        if (gSettingsView) gSettingsView = retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            gSettingsView, S("initWithFrame:"), bounds));
        if (!gSettingsView) return;
        id dim = M(CLS("UIColor"), "blackColor");
        if (dim && responds(dim, "colorWithAlphaComponent:"))
            dim = ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                dim, S("colorWithAlphaComponent:"), 0.35);
        MV1(gSettingsView, "setBackgroundColor:", dim);
    }
    id subs = M(gSettingsView, "subviews");
    NSUInteger n = MCount(subs);
    for (NSUInteger i = 0; i < n; i++) MV(MAt(subs, i), "removeFromSuperview");
    gGridSwitch = NULL;
    gEditSwitch = NULL;
    gDragSwitch = NULL;
    loadEditModeOnce();
    // tap outside to close: full-screen dim button behind panel
    makePanelButton(gSettingsView, "", bounds, "settingsClose:");
    CGFloat pw = 320;
    CGFloat ph = 432; // v11.8: + fixed home screen row
    if (ph > bounds.size.height - 80) ph = bounds.size.height - 80;
    CGFloat px = (bounds.size.width - pw) / 2;
    CGFloat py = (bounds.size.height - ph) / 2;
    id panel = M(CLS("UIView"), "alloc");
    if (!panel) return;
    panel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        panel, S("initWithFrame:"), rectMake(px, py, pw, ph));
    MV1(panel, "setBackgroundColor:", M(CLS("UIColor"), "systemBackgroundColor"));
    MVD(M(panel, "layer"), "setCornerRadius:", 18);
    MVB(panel, "setClipsToBounds:", YES);
    MV1(gSettingsView, "addSubview:", panel);
    MV(panel, "release");
    id fontCls = CLS("UIFont");
    id title = M(CLS("UILabel"), "alloc");
    if (title) {
        title = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            title, S("initWithFrame:"), rectMake(16, 14, pw - 32, 24));
        MV1(title, "setText:", nsstr("\xe7\xbd\x91\xe6\xa0\xbc\xe8\xae\xbe\xe7\xbd\xae")); // grid settings
        MVL(title, "setTextAlignment:", 1);
        if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
            MV1(title, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                fontCls, S("boldSystemFontOfSize:"), 16));
        MV1(panel, "addSubview:", title);
        MV(title, "release");
    }
    id rowLabel = M(CLS("UILabel"), "alloc");
    if (rowLabel) {
        rowLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            rowLabel, S("initWithFrame:"), rectMake(48, 52, 160, 32));
        MV1(rowLabel, "setText:", nsstr("\xe7\xbd\x91\xe6\xa0\xbc\xe6\xa8\xa1\xe5\xbc\x8f")); // grid mode
        MV1(panel, "addSubview:", rowLabel);
        MV(rowLabel, "release");
    }
    id sw = M(CLS("UISwitch"), "alloc");
    if (sw) {
        sw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            sw, S("initWithFrame:"), rectMake(pw - 16 - 51, 52, 51, 31));
        MVB(sw, "setOn:", gEnabled);
        if (responds(sw, "addTarget:action:forControlEvents:"))
            ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                sw, S("addTarget:action:forControlEvents:"),
                gHelper, S("gridSwitchChanged:"), 4096); // valueChanged
        MV1(panel, "addSubview:", sw);
        gGridSwitch = sw; // owned by panel hierarchy
        MV(sw, "release");
    }
    id editLabel = M(CLS("UILabel"), "alloc");
    if (editLabel) {
        editLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            editLabel, S("initWithFrame:"), rectMake(48, 96, 200, 32));
        // long-press to change icon / name
        MV1(editLabel, "setText:", nsstr("\xe9\x95\xbf\xe6\x8c\x89\xe4\xbf\xae\xe6\x94\xb9\xe5\x9b\xbe\xe6\xa0\x87/\xe5\x90\x8d\xe7\xa7\xb0"));
        MV1(panel, "addSubview:", editLabel);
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
        MV1(panel, "addSubview:", esw);
        gEditSwitch = esw; // owned by panel hierarchy
        MV(esw, "release");
    }
    addRowIcon(panel, "square.grid.2x2", 52);
    addRowIcon(panel, "pencil", 96);
    // v11.3: long-press drag-to-reorder switch
    {
        id dragLabel = M(CLS("UILabel"), "alloc");
        if (dragLabel) {
            dragLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                dragLabel, S("initWithFrame:"), rectMake(48, 140, 200, 32));
            // long-press drag to reorder
            MV1(dragLabel, "setText:", nsstr("\xe9\x95\xbf\xe6\x8c\x89\xe6\x8b\x96\xe5\x8a\xa8\xe6\x8e\x92\xe5\xba\x8f"));
            MV1(panel, "addSubview:", dragLabel);
            MV(dragLabel, "release");
        }
        id dsw = M(CLS("UISwitch"), "alloc");
        if (dsw) {
            dsw = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                dsw, S("initWithFrame:"), rectMake(pw - 16 - 51, 140, 51, 31));
            MVB(dsw, "setOn:", gDragMode);
            if (responds(dsw, "addTarget:action:forControlEvents:"))
                ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
                    dsw, S("addTarget:action:forControlEvents:"),
                    gHelper, S("dragSwitchChanged:"), 4096);
            MV1(panel, "addSubview:", dsw);
            gDragSwitch = dsw;
            MV(dsw, "release");
        }
        addRowIcon(panel, "arrow.up.and.down.and.arrow.left.and.right", 140);
    }
    // v11.17: layout scheme selector (two / three / four)
    addRowIcon(panel, "rectangle.grid.2x2", 184);
    id layoutLabel = M(CLS("UILabel"), "alloc");
    if (layoutLabel) {
        layoutLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
            layoutLabel, S("initWithFrame:"), rectMake(48, 184, 200, 32));
        MV1(layoutLabel, "setText:", nsstr("\xe6\x98\xbe\xe7\xa4\xba\xe6\x96\xb9\xe6\xa1\x88")); // display scheme
        MV1(panel, "addSubview:", layoutLabel);
        MV(layoutLabel, "release");
    }
    {
        const char *titles[3] = {
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\xa4\xe4\xb8\xaa", // two per row
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\x89\xe4\xb8\xaa", // three per row
            "\xe4\xb8\x80\xe8\xa1\x8c\xe5\x9b\x9b\xe4\xb8\xaa"  // four per row
        };
        // stable mode values: 0=two, 3=three, 1=four (2 was native)
        const NSInteger tags[3] = {0, 3, 1};
        CGFloat segW = (pw - 32 - 16) / 3;
        for (NSInteger i = 0; i < 3; i++) {
            id seg = makePanelButton(panel, titles[i],
                        rectMake(16 + i * (segW + 8), 222, segW, 36),
                        "layoutTapped:");
            if (seg) {
                MVL(seg, "setTag:", tags[i]);
                BOOL sel = (gLayoutMode == tags[i]);
                MV1(seg, "setBackgroundColor:",
                    sel ? M(CLS("UIColor"), "systemBlueColor")
                        : M(CLS("UIColor"), "secondarySystemBackgroundColor"));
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
    // v11.8: fixed home screen picker — step to a page number or
    // pin the page currently shown behind the panel. Persisted as
    // __homePage__; entry returns there, house icon sits there.
    addRowIcon(panel, "house", 270);
    {
        id homeLabel = M(CLS("UILabel"), "alloc");
        if (homeLabel) {
            homeLabel = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                homeLabel, S("initWithFrame:"), rectMake(48, 270, 72, 32));
            // fixed home screen
            MV1(homeLabel, "setText:", nsstr("\xe5\x9b\xba\xe5\xae\x9a\xe4\xb8\xbb\xe5\xb1\x8f"));
            MV1(panel, "addSubview:", homeLabel);
            MV(homeLabel, "release");
        }
        NSInteger home = effectiveHomePage();
        NSInteger pageTotal = realPageCount();
        // value: page N (built without variadic stringWithFormat:)
        id numCls = CLS("NSNumber");
        id numStr = NULL;
        if (numCls && responds(numCls, "numberWithInteger:")) {
            id num = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                numCls, S("numberWithInteger:"), home + 1);
            if (num) numStr = M(num, "stringValue");
        }
        id pageText = nsstr("\xe7\xac\xac"); // di
        if (pageText && numStr)
            pageText = M1(pageText, "stringByAppendingString:", numStr);
        if (pageText)
            pageText = M1(pageText, "stringByAppendingString:",
                          nsstr("\xe9\xa1\xb5")); // ye
        id homeValue = M(CLS("UILabel"), "alloc");
        if (homeValue) {
            homeValue = ((id (*)(id, SEL, CGRect))objc_msgSend)(
                homeValue, S("initWithFrame:"), rectMake(156, 270, 48, 32));
            MV1(homeValue, "setText:", pageText);
            MVL(homeValue, "setTextAlignment:", 1);
            if (fontCls && responds(fontCls, "boldSystemFontOfSize:"))
                MV1(homeValue, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    fontCls, S("boldSystemFontOfSize:"), 15));
            MV1(panel, "addSubview:", homeValue);
            MV(homeValue, "release");
        }
        const char *stepTitles[2] = {"\xe2\x80\xb9", "\xe2\x80\xba"}; // < >
        for (NSInteger i = 0; i < 2; i++) {
            id step = makePanelButton(panel, stepTitles[i],
                        rectMake(i == 0 ? 122 : 206, 268, 32, 36),
                        "homePageTapped:");
            if (step) {
                MVL(step, "setTag:", i == 0 ? -1 : 1);
                MV1(step, "setBackgroundColor:",
                    M(CLS("UIColor"), "secondarySystemBackgroundColor"));
                MVD(M(step, "layer"), "setCornerRadius:", 10);
                MVB(step, "setClipsToBounds:", YES);
                BOOL enabled = (i == 0) ? (home > 0)
                                        : (home < pageTotal - 1);
                MVB(step, "setEnabled:", enabled);
                MVD(step, "setAlpha:", enabled ? 1.0 : 0.35);
            }
        }
        // pin current page (tag 0)
        id curBtn = makePanelButton(panel, "\xe5\xbd\x93\xe5\x89\x8d\xe9\xa1\xb5",
                        rectMake(244, 268, 60, 36), "homePageTapped:");
        if (curBtn) {
            MVL(curBtn, "setTag:", 0);
            BOOL isHome = (gCurrentPage == home);
            MV1(curBtn, "setBackgroundColor:",
                isHome ? M(CLS("UIColor"), "secondarySystemBackgroundColor")
                       : M(CLS("UIColor"), "systemBlueColor"));
            if (responds(curBtn, "setTitleColor:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    curBtn, S("setTitleColor:forState:"),
                    isHome ? M(CLS("UIColor"), "labelColor")
                           : M(CLS("UIColor"), "whiteColor"), 0);
            MVD(M(curBtn, "layer"), "setCornerRadius:", 10);
            MVB(curBtn, "setClipsToBounds:", YES);
            id lbl = M(curBtn, "titleLabel");
            if (lbl && fontCls && responds(fontCls, "systemFontOfSize:"))
                MV1(lbl, "setFont:", ((id (*)(id, SEL, CGFloat))objc_msgSend)(
                    fontCls, S("systemFontOfSize:"), 13));
        }
    }
    id wallBtn = makePanelButton(panel, "\xe9\x80\x89\xe6\x8b\xa9\xe5\xa3\x81\xe7\xba\xb8",
                    rectMake(16, 318, (pw - 40) / 2, 44), "settingsWallpaper:");
    if (wallBtn) {
        id img = symbolImage("photo");
        if (img && responds(wallBtn, "setImage:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                wallBtn, S("setImage:forState:"), img, 0);
    }
    id clearBtn = makePanelButton(panel, "\xe6\xb8\x85\xe9\x99\xa4\xe5\xa3\x81\xe7\xba\xb8",
                    rectMake(24 + (pw - 40) / 2, 318, (pw - 40) / 2, 44), "settingsClearWallpaper:");
    if (clearBtn) {
        id img = symbolImage("trash");
        if (img && responds(clearBtn, "setImage:forState:"))
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                clearBtn, S("setImage:forState:"), img, 0);
    }
    makePanelButton(panel, "\xe5\x85\xb3\xe9\x97\xad",
                    rectMake(16, ph - 56, pw - 32, 44), "settingsClose:");
    if (M(gSettingsView, "superview") != view) {
        MV(gSettingsView, "removeFromSuperview");
        MV1(view, "addSubview:", gSettingsView);
    }
    if (!rectEqual(MRect(gSettingsView, "frame"), bounds))
        MVRect(gSettingsView, "setFrame:", bounds);
    MVB(gSettingsView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gSettingsView);
}

static void helperLayoutTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    if ((tag != 0 && tag != 1 && tag != 3) || tag == gLayoutMode) return;
    gLayoutMode = tag;
    gEditLoaded = YES;
    savePrefs(); // persist layout scheme
    gGridBuilt = NO; // rebuild in new layout immediately
    refresh();
    showSettingsPanel(); // redraw selection state, panel stays on top
}
// v11.8: tag -1/+1 steps the fixed home page, tag 0 pins the
// page currently shown. Clamped to existing screens, persisted.
static void helperHomePageTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    if (!sender || !responds(sender, "tag")) return;
    NSInteger tag = ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag"));
    NSInteger home = (tag == 0) ? gCurrentPage : effectiveHomePage() + tag;
    if (home < 0) home = 0;
    if (home > realPageCount() - 1) home = realPageCount() - 1;
    if (home == gHomePage && tag != 0) return;
    gHomePage = home;
    gEditLoaded = YES;
    savePrefs(); // persist __homePage__
    updatePageIndicator(); // house icon moves immediately
    showSettingsPanel(); // redraw value / button states
}
static void helperDragSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gDragMode = sender ? MB(sender, "isOn") : !gDragMode;
    gEditLoaded = YES;
    savePrefs();
}
static void helperEditSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gEditMode = sender ? MB(sender, "isOn") : !gEditMode;
    gEditLoaded = YES;
    saveEditMode();
}
// ---- v11.3: long-press drag reorder across pages ----
// Switch relations: grid switch = show grid; drag switch = long-press
// may drag (off = no drag, avoids mis-touch); edit switch = long-press
// rename/icon menu. Drag ON + edit ON: long-press and move = drag,
// long-press release without moving = rename/icon menu. Drag OFF +
// edit ON: long-press = menu only. Both OFF: long-press does nothing.
static CGPoint dragLocation(id recognizer, id view) {
    CGPoint pt = {0, 0};
    if (recognizer && view && responds(recognizer, "locationInView:"))
        pt = ((CGPoint (*)(id, SEL, id))objc_msgSend)(
            recognizer, S("locationInView:"), view);
    return pt;
}
// v11.8: frame of slot `pos` inside a screen's vertical scroll
// content (pos is unbounded; rows just keep going down).
static CGRect dragPosFrame(NSInteger pos) {
    NSInteger col = (gBuiltCols > 0) ? pos % gBuiltCols : 0;
    NSInteger row = (gBuiltCols > 0) ? pos / gBuiltCols : pos;
    return rectMake(16 + col * (gBuiltCellW + 12),
                    gBuiltTopPad + row * (gBuiltCellH + gBuiltRowGap),
                    gBuiltCellW, gBuiltCellH);
}
// Preview: other cards shift to open a gap at (gDragTgtPage,
// gDragTgtPos). Cards never change screen during preview; the
// source screen closes its gap, the target screen opens one.
static void dragShiftOthers(void) {
    if (!gCardViews || gDragIdx < 0) return;
    id uiCls = CLS("UIView");
    if (uiCls && responds(uiCls, "beginAnimations:context:"))
        ((void (*)(id, SEL, id, void *))objc_msgSend)(
            uiCls, S("beginAnimations:context:"), NULL, NULL);
    if (uiCls && responds(uiCls, "setAnimationDuration:"))
        ((void (*)(id, SEL, double))objc_msgSend)(
            uiCls, S("setAnimationDuration:"), 0.25);
    NSUInteger count = MCount(gCardViews);
    for (NSUInteger i = 0; i < count; i++) {
        if ((NSInteger)i == gDragIdx) continue;
        NSInteger pg = 0, pos = 0;
        if (!pagePosForIndex((NSInteger)i, &pg, &pos)) continue;
        NSInteger disp = pos;
        if (pg == gDragSrcPage && pg == gDragTgtPage) {
            if (gDragSrcPos < gDragTgtPos && pos > gDragSrcPos &&
                pos <= gDragTgtPos) disp = pos - 1;
            else if (gDragSrcPos > gDragTgtPos && pos >= gDragTgtPos &&
                     pos < gDragSrcPos) disp = pos + 1;
        } else if (pg == gDragSrcPage) {
            if (pos > gDragSrcPos) disp = pos - 1; // close the gap
        } else if (pg == gDragTgtPage) {
            if (pos >= gDragTgtPos) disp = pos + 1; // open a gap
        }
        id card = MAt(gCardViews, i);
        if (!card || isKind(card, "NSNull")) continue;
        id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                      ? MAt(gPageViews, (NSUInteger)pg) : NULL;
        if (page && M(card, "superview") != page) {
            MV(card, "removeFromSuperview");
            MV1(page, "addSubview:", card);
        }
        MVRect(card, "setFrame:", dragPosFrame(disp));
    }
    // keep each screen's scrollable height in sync with the preview
    // (gap may push the last row past the old content height)
    for (NSInteger pg = 0; pg < effectivePageCount(); pg++) {
        id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                      ? MAt(gPageViews, (NSUInteger)pg) : NULL;
        if (!page || !responds(page, "setContentSize:")) continue;
        NSInteger n = pageItemCount(pg);
        if (pg == gDragTgtPage && pg != gDragSrcPage) n += 1;
        if (pg == gDragSrcPage && pg != gDragTgtPage) n -= 1;
        if (n < 0) n = 0;
        CGSize pcs;
        pcs.width = gBuiltWidth;
        pcs.height = pageContentHeight(n, gBuiltCols, gBuiltCellH,
                                       gBuiltTopPad, gBuiltWidth,
                                       gBuiltHeight);
        ((void (*)(id, SEL, CGSize))objc_msgSend)(
            page, S("setContentSize:"), pcs);
    }
    if (uiCls && responds(uiCls, "commitAnimations"))
        MV(uiCls, "commitAnimations");
}
static void dragCancelAutoScroll(void) {
    id nsObj = CLS("NSObject");
    if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
        ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
            nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
            gHelper, S("dragAutoScroll:"), NULL);
    gDragAutoScheduled = NO;
    gDragAutoDirY = 0;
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
    NSInteger col = (NSInteger)((gDragLast.x - 16) / (gBuiltCellW + 12));
    if (gDragLast.x < 16) col = 0;
    if (col < 0) col = 0;
    if (col > gBuiltCols - 1) col = gBuiltCols - 1;
    // finger y in the screen's scroll-content coordinates; rows are
    // unbounded, dropping below the last row appends at the end
    CGFloat contentY = gDragLast.y + pageOffY; // v11.15 full-screen page
    NSInteger row = 0;
    if (contentY > gBuiltTopPad)
        row = (NSInteger)((contentY - gBuiltTopPad) /
                          (gBuiltCellH + gBuiltRowGap));
    NSInteger pos = row * gBuiltCols + col;
    NSInteger excl = pageItemCount(pg) - (pg == gDragSrcPage ? 1 : 0);
    if (excl < 0) excl = 0;
    if (pos > excl) pos = excl;
    if (pos < 0) pos = 0;
    if (pg != gDragTgtPage || pos != gDragTgtPos) {
        gDragTgtPage = pg;
        gDragTgtPos = pos;
        dragShiftOthers();
    }
    // left/right edge dwell -> flip screen after ~0.6s; dwelling at
    // the right edge of the LAST screen creates a provisional new
    // sub-screen to drop into (kept only if dropped there)
    NSInteger dir = 0;
    if (gDragLast.x < 44 && pg > 0) dir = -1;
    else if (gDragLast.x > width - 44 &&
             (pg < effectivePageCount() - 1 ||
              (pg == realPageCount() - 1 && !gDragProvisional))) dir = 1;
    id nsObj = CLS("NSObject");
    if (dir != gDragEdgeDir) {
        if (nsObj && responds(nsObj, "cancelPreviousPerformRequestsWithTarget:selector:object:"))
            ((void (*)(id, SEL, id, SEL, id))objc_msgSend)(
                nsObj, S("cancelPreviousPerformRequestsWithTarget:selector:object:"),
                gHelper, S("dragEdgeFlip:"), NULL);
        gDragEdgeDir = dir;
        if (dir != 0 && gHelper &&
            responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("dragEdgeFlip:"), NULL, 0.6);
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
        if (!gDragAutoScheduled && gHelper &&
            responds(gHelper, "performSelector:withObject:afterDelay:")) {
            gDragAutoScheduled = YES;
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(
                gHelper, S("performSelector:withObject:afterDelay:"),
                S("dragAutoScroll:"), NULL, 0.08);
        }
    }
}
static void helperDragAutoScroll(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    gDragAutoScheduled = NO;
    if (!gDragging || gDragAutoDirY == 0 || !gOverlay) return;
    NSInteger pg = gCurrentPage;
    if (pg < 0) pg = 0;
    if (pg > effectivePageCount() - 1) pg = effectivePageCount() - 1;
    id page = (gPageViews && pg < (NSInteger)MCount(gPageViews))
                  ? MAt(gPageViews, (NSUInteger)pg) : NULL;
    if (!page || !responds(page, "setContentOffset:")) return;
    CGFloat oy = MRect(page, "bounds").origin.y + gDragAutoDirY * 12;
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
    if (next >= effectivePageCount()) {
        // past the last screen: create the provisional new sub-screen
        if (gDragProvisional || next != realPageCount()) {
            gDragEdgeDir = 0; return;
        }
        gDragProvisional = YES;
        id pv = makePageView(next, width, height, height + 1);
        if (!pv) { gDragProvisional = NO; gDragEdgeDir = 0; return; }
        MVB(pv, "setScrollEnabled:", NO); // still dragging
        if (responds(gOverlay, "setContentSize:")) {
            CGSize cs; cs.width = width * (next + 1); cs.height = height;
            ((void (*)(id, SEL, CGSize))objc_msgSend)(
                gOverlay, S("setContentSize:"), cs);
        }
    }
    CGPoint off; off.x = next * width; off.y = 0;
    if (responds(gOverlay, "setContentOffset:animated:"))
        ((void (*)(id, SEL, CGPoint, BOOL))objc_msgSend)(
            gOverlay, S("setContentOffset:animated:"), off, YES);
    gCurrentPage = next;
    updatePageIndicator();
    gDragEdgeDir = 0; // re-arm if finger still at edge
    dragUpdateTarget();
}
static void dragMoveObject(id arr, NSInteger from, NSInteger to) {
    if (!arr || from == to) return;
    if (from < 0 || to < 0 || (NSUInteger)from >= MCount(arr) ||
        (NSUInteger)to >= MCount(arr)) return;
    id obj = retain(MAt(arr, (NSUInteger)from));
    if (!obj) return;
    if (responds(arr, "removeObjectAtIndex:"))
        ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
            arr, S("removeObjectAtIndex:"), (NSUInteger)from);
    if (responds(arr, "insertObject:atIndex:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            arr, S("insertObject:atIndex:"), obj, (NSUInteger)to);
    MV(obj, "release");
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
    NSInteger from = gDragIdx;
    NSInteger srcPg = gDragSrcPage, srcPos = gDragSrcPos;
    NSInteger tgtPg = gDragTgtPage, tgtPos = gDragTgtPos;
    BOOL provisional = gDragProvisional;
    gDragging = NO; gDragMoved = NO; gDragIdx = -1; gDragTarget = -1;
    gDragProvisional = NO;
    gSuppressTapUntil = nowSeconds() + 1.0;
    if (moved && from >= 0 && gPages &&
        (tgtPg != srcPg || tgtPos != srcPos)) {
        id folder = retain(MAt(gFolders, (NSUInteger)from));
        // final flattened index: insertion point in the list with
        // the dragged app removed (screens before target, adjusted)
        NSInteger finalIdx = tgtPos;
        for (NSInteger pg = 0; pg < tgtPg; pg++) {
            NSInteger n = pageItemCount(pg);
            if (pg == srcPg) n -= 1;
            finalIdx += n;
        }
        // apply to screen assignment
        id srcPage = (srcPg < (NSInteger)MCount(gPages))
                         ? MAt(gPages, (NSUInteger)srcPg) : NULL;
        if (srcPage && responds(srcPage, "removeObjectAtIndex:") &&
            srcPos < (NSInteger)MCount(srcPage))
            ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                srcPage, S("removeObjectAtIndex:"), (NSUInteger)srcPos);
        if (tgtPg >= (NSInteger)MCount(gPages)) {
            // dropped on the provisional screen: it becomes real
            id newPage = M(CLS("NSMutableArray"), "array");
            if (newPage) MV1(gPages, "addObject:", newPage);
        }
        id tgtPage = (tgtPg < (NSInteger)MCount(gPages))
                         ? MAt(gPages, (NSUInteger)tgtPg) : NULL;
        if (tgtPage && folder && responds(tgtPage, "insertObject:atIndex:")) {
            NSInteger at = tgtPos;
            if (at > (NSInteger)MCount(tgtPage))
                at = (NSInteger)MCount(tgtPage);
            if (at < 0) at = 0;
            ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                tgtPage, S("insertObject:atIndex:"), folder, (NSUInteger)at);
        }
        // empty sub-screens disappear (home always stays); land on
        // the screen the app was dropped on, index adjusted
        NSInteger landPage = tgtPg;
        for (NSInteger i = (NSInteger)MCount(gPages) - 1; i >= 1; i--) {
            if (MCount(MAt(gPages, (NSUInteger)i)) == 0 &&
                responds(gPages, "removeObjectAtIndex:")) {
                ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
                    gPages, S("removeObjectAtIndex:"), (NSUInteger)i);
                if (i < landPage) landPage--;
                // fixed home follows its screen; if the home screen
                // itself disappeared, fall back to the first page
                if (i < gHomePage) gHomePage--;
                else if (i == gHomePage) gHomePage = 0;
            }
        }
        if (landPage < 0) landPage = 0;
        if (landPage > realPageCount() - 1) landPage = realPageCount() - 1;
        gCurrentPage = landPage;
        // keep parallel arrays flattened in the same order
        dragMoveObject(gFolders, from, finalIdx);
        dragMoveObject(gNames, from, finalIdx);
        dragMoveObject(gVersions, from, finalIdx);
        dragMoveObject(gBundleIds, from, finalIdx);
        dragMoveObject(gIcons, from, finalIdx);
        dragMoveObject(gCustomIcons, from, finalIdx);
        dragMoveObject(gColors, from, finalIdx);
        dragMoveObject(gSigs, from, finalIdx);
        if (folder) MV(folder, "release");
        saveOrder(); // __order__ + __pages__
        gDataVersion++;
    } else if (provisional && gCurrentPage > realPageCount() - 1) {
        gCurrentPage = realPageCount() - 1; // provisional screen gone
    }
    gGridBuilt = NO;
    refresh(); // rebuild at final positions (also restores on cancel)
}
static void helperCardLongPressed(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    id view = M(recognizer, "view");
    if (!view || !responds(view, "tag")) return;
    id host = gOverlay ? M(gOverlay, "superview") : NULL;
    if (!host) host = topView();
    if (!host) return;
    CGPoint pt = dragLocation(recognizer, host);
    if (state == 1) { // Began
        if (!gDragMode && !gEditMode) return;
        NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag"));
        if (idx < 0 || (NSUInteger)idx >= MCount(gFolders)) return;
        gSelected = idx;
        gDragStart = pt; gDragLast = pt;
        gDragMoved = NO;
        if (!gDragMode) return; // edit-only: menu on release (Ended)
        gDragging = YES;
        gDragIdx = idx; gDragTarget = idx;
        gDragProvisional = NO;
        gDragAutoDirY = 0; gDragAutoScheduled = NO;
        if (!pagePosForIndex(idx, &gDragSrcPage, &gDragSrcPos)) {
            gDragSrcPage = 0; gDragSrcPos = idx;
        }
        gDragTgtPage = gDragSrcPage; gDragTgtPos = gDragSrcPos;
        id container = (gCardViews && (NSUInteger)idx < MCount(gCardViews))
                           ? MAt(gCardViews, (NSUInteger)idx) : NULL;
        if (!container || isKind(container, "NSNull")) {
            gDragging = NO; return;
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
            struct { CGFloat a, b, c, d, tx, ty; } tr = {1.08, 0, 0, 1.08, 0, 0};
            if (responds(snap, "setTransform:"))
                ((void (*)(id, SEL, typeof(tr)))objc_msgSend)(
                    snap, S("setTransform:"), tr);
            MVD(snap, "setAlpha:", 0.92);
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
    } else if (state == 2) { // Changed
        if (!gDragging) return;
        gDragLast = pt;
        CGFloat dx = pt.x - gDragStart.x, dy = pt.y - gDragStart.y;
        if (dx * dx + dy * dy > 144) gDragMoved = YES;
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
        if (gDragMoved) dragUpdateTarget();
    } else if (state == 3) { // Ended
        if (gDragging) {
            BOOL wasMoved = gDragMoved;
            NSInteger idx = gDragIdx;
            dragEnd(NO);
            if (!wasMoved && gEditMode) {
                gSelected = idx;
                showPanel(0); // long-press without moving: edit menu
            }
        } else if (gEditMode && !gDragMode) {
            // edit-only mode: menu on release
            NSInteger idx = ((NSInteger (*)(id, SEL))objc_msgSend)(view, S("tag"));
            if (idx < 0 || (NSUInteger)idx >= MCount(gFolders)) return;
            gSelected = idx;
            gSuppressTapUntil = nowSeconds() + 1.0;
            showPanel(0);
        }
    } else if (state == 4 || state == 5) { // Cancelled / Failed
        if (gDragging) dragEnd(YES);
    }
}
static BOOL appsCountChanged(void) {
    id entries = dirEntries(appsDirPath());
    NSUInteger n = 0;
    for (NSUInteger i = 0; i < MCount(entries); i++)
        if (hasSuffix(MAt(entries, i), ".app")) n++;
    return n != MCount(gFolders);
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
    hideSettings();
    if (gAddFlowHidden) { // manual return from add flow
        finishAddFlow();
    }
}
static void helperGridSwitch(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gEnabled = sender ? MB(sender, "isOn") : !gEnabled;
    if (gEnabled) gForceHomePage = YES; // reopening grid lands on home
    gAddFlowHidden = NO;
    gAddFlowSeenPresented = NO;
    gAddFlowQuietChecks = 0;
    savePrefs(); // persist grid mode, auto-restore next entry
    if (gEnabled) rescanApps();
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
static void helperSettingsWallpaper(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    hideSettings();
    gPickMode = 1;
    presentPicker();
}
static void helperSettingsClearWallpaper(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    id fm = M(CLS("NSFileManager"), "defaultManager");
    id path = wallpaperPath();
    if (fm && path && responds(fm, "removeItemAtPath:error:"))
        ((BOOL (*)(id, SEL, id, id *))objc_msgSend)(
            fm, S("removeItemAtPath:error:"), path, NULL);
    invalidateWallpaper();
    clearWallAvg();
    refresh();
    showSettingsPanel();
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
static void helperMenuRename(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showPanel(1);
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
    if (!isHost()) return;
    Class nsObject = objc_getClass("NSObject");
    if (!nsObject) return;
    Class helperCls = objc_getClass("LCSimpleGridHelper");
    if (!helperCls) {
        helperCls = objc_allocateClassPair(nsObject, "LCSimpleGridHelper", 0);
        if (!helperCls) return;
        class_addMethod(helperCls, S("installGrid:"), (IMP)helperInstall, "v@:@");
        class_addMethod(helperCls, S("appLifecycle:"), (IMP)helperLifecycle, "v@:@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldRecognizeSimultaneouslyWithGestureRecognizer:"), (IMP)helperShouldSimultaneous, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldRequireFailureOfGestureRecognizer:"), (IMP)helperShouldRequireFailure, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldBeRequiredToFailByGestureRecognizer:"), (IMP)helperShouldRequireFailure, "B@:@@");
        class_addMethod(helperCls, S("gestureRecognizer:shouldReceiveTouch:"), (IMP)helperShouldReceiveTouch, "B@:@@");
        class_addMethod(helperCls, S("appTapped:"), (IMP)helperAppTapped, "v@:@");
        class_addMethod(helperCls, S("scrollViewDidScroll:"), (IMP)helperScrollDidScroll, "v@:@");
        class_addMethod(helperCls, S("menuRename:"), (IMP)helperMenuRename, "v@:@");
        class_addMethod(helperCls, S("menuIcon:"), (IMP)helperMenuIcon, "v@:@");
        class_addMethod(helperCls, S("menuCancel:"), (IMP)helperMenuCancel, "v@:@");
        class_addMethod(helperCls, S("menuUninstall:"), (IMP)helperMenuUninstall, "v@:@");
        class_addMethod(helperCls, S("menuResetData:"), (IMP)helperMenuResetData, "v@:@");
        class_addMethod(helperCls, S("uninstallConfirm:"), (IMP)helperUninstallConfirm, "v@:@");
        class_addMethod(helperCls, S("resetDataConfirm:"), (IMP)helperResetDataConfirm, "v@:@");
        class_addMethod(helperCls, S("renameSave:"), (IMP)helperRenameSave, "v@:@");
        class_addMethod(helperCls, S("editSwitchChanged:"), (IMP)helperEditSwitch, "v@:@");
        class_addMethod(helperCls, S("layoutTapped:"), (IMP)helperLayoutTapped, "v@:@");
        class_addMethod(helperCls, S("homePageTapped:"), (IMP)helperHomePageTapped, "v@:@");
        class_addMethod(helperCls, S("cardLongPressed:"), (IMP)helperCardLongPressed, "v@:@");
        class_addMethod(helperCls, S("dragSwitchChanged:"), (IMP)helperDragSwitch, "v@:@");
        class_addMethod(helperCls, S("dragEdgeFlip:"), (IMP)helperDragEdgeFlip, "v@:@");
        class_addMethod(helperCls, S("dragAutoScroll:"), (IMP)helperDragAutoScroll, "v@:@");
        class_addMethod(helperCls, S("settingsTapped:"), (IMP)helperSettingsTapped, "v@:@");
        class_addMethod(helperCls, S("addTapped:"), (IMP)helperAddTapped, "v@:@");
        class_addMethod(helperCls, S("addFlowCheck:"), (IMP)helperAddFlowCheck, "v@:@");
        class_addMethod(helperCls, S("addFlowRescan:"), (IMP)helperAddFlowRescan, "v@:@");
        class_addMethod(helperCls, S("settingsClose:"), (IMP)helperSettingsClose, "v@:@");
        class_addMethod(helperCls, S("gridSwitchChanged:"), (IMP)helperGridSwitch, "v@:@");
        class_addMethod(helperCls, S("settingsWallpaper:"), (IMP)helperSettingsWallpaper, "v@:@");
        class_addMethod(helperCls, S("settingsClearWallpaper:"), (IMP)helperSettingsClearWallpaper, "v@:@");
        class_addMethod(helperCls, S("imagePickerController:didFinishPickingMediaWithInfo:"), (IMP)helperPickerDone, "v@:@@");
        class_addMethod(helperCls, S("imagePickerControllerDidCancel:"), (IMP)helperPickerCancel, "v@:@");
        class_addMethod(helperCls, S("documentPicker:didPickDocumentsAtURLs:"), (IMP)helperDocPickerDone, "v@:@@");
        class_addMethod(helperCls, S("documentPickerWasCancelled:"), (IMP)helperDocPickerCancel, "v@:@");
        class_addMethod(helperCls, S("gridAddToastHide:"), (IMP)helperGridAddToastHide, "v@:@");
        class_addMethod(helperCls, S("gridAddPoll:"), (IMP)helperGridAddPoll, "v@:@");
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
    // scan + cover immediately, delayed call is only a fallback
    // for when the host view was not ready yet.
    if (gEnabled) scanAppsAsync();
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
}
