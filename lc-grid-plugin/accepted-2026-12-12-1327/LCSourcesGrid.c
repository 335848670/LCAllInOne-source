// LCSourcesGrid.c v2 — 源页面网格插件 (independent dylib), simplified.
// Main page only: title, search + updates row, source grid cards.
// Settings only: wallpaper, display scheme, native, manage, add,
// restore ignored. Manual refresh only: entering the page shows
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
// Native/manage/add entries call LCSVBrowser (manage/add/original)
// when present, else revealing the original page.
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
static BOOL classNameContains(id o, const char *sub) {
    if (!o) return NO;
    const char *n = class_getName(object_getClass(o));
    return n && strstr(n, sub) != NULL;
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
    static const char *names[96];
    static id values[96];
    static int used = 0;
    for (int i = 0; i < used; i++)
        if (names[i] == k || strcmp(names[i], k) == 0) return values[i];
    id v = retain(nsstr(k));
    if (used < 96) { names[used] = k; values[used] = v; used++; }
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
static id gWallView = NULL, gShadeView = NULL;
static id gHeaderView = NULL;
static id gSearchField = NULL;
static id gSearchPlaceholder = NULL; // own dark placeholder label (system attributedPlaceholder stayed faint on device)
static id gUpdatesBtn = NULL;
static id gContentScroll = NULL;
static CGFloat gContentTop = 0; // header+search height; cards start below it inside a full-screen scroll
static id gFloatBtn = NULL;         // 网格 return pill in native mode
static id gPanelView = NULL;        // settings/detail dim view
static NSInteger gSelectedApp = -1;
static BOOL gRefreshing = NO;
static BOOL gSwizzled = NO;
static BOOL gObservers = NO;
static CGFloat gBuiltW = 0, gBuiltH = 0;
static id gWallImage = NULL;
static BOOL gWallTried = NO;
static id gIconCache = NULL;        // url -> UIImage
static BOOL gIconFetchScheduled = NO;
static BOOL gAppsLoadedAll = NO;    // all sources' apps parsed
static id gAppsLoadedSource = NULL; // single source name parsed, or NULL
static NSInteger gCachedUpdateCount = -1;
static BOOL gCountParseScheduled = NO;
static BOOL gFallbackScheduled = NO;
static id gDataOrigin = NULL;      // diagnostics: where data came from
static NSInteger gInstalledCount = -1; // diagnostics: installed apps found
static NSInteger gMatchedCount = -1;   // diagnostics: source apps matched installed
static id gBgAddresses = NULL;     // captured on main for bg fetch
static id gBgInstalledMap = NULL;  // captured on main for bg parse
static BOOL gManualRefreshing = NO; // only manual refresh may load/fetch
static NSInteger gManualGen = 0;    // timeout generation guard
static id gRefreshControl = NULL;   // pull-to-refresh, ended when done
static NSInteger gCatalogsMissing = 0; // persisted, shown before apps load
static NSInteger gDataVersion = 0;  // bump to invalidate refresh signature
static NSInteger gBuiltMode = -1, gBuiltFilter = -1, gBuiltDataVersion = -1;
static id gBuiltQuery = NULL, gBuiltSourceFilter = NULL, gLastHostView = NULL;
static NSInteger gBuiltCols = 0;
static BOOL gBuiltWall = NO;
static BOOL gBuiltManual = NO;

static void refresh(void);
static void endSpinnerUI(void);
static void rebuildContent(void);
static void loadData(BOOL force);
static void ensureAppsLoaded(id onlySource); // NULL = all sources
static void recomputeCounts(void);
static void scheduleCountParse(void);
static void triggerCatalogLoad(BOOL refresh);
static id storeShared(void);
static void refreshInstalledFields(void);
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
        const char *akeys[14] = {"name","bundle","version","build","icon",
            "source","sourceAddress","download","downloads","developer","summary","installed",
            "installedVersion","installedBuild"};
        for (NSUInteger i = 0; i < MCount(ca); i++) {
            id a0 = MAt(ca, i);
            if (!isKind(a0, "NSDictionary")) continue;
            id a = newDict();
            for (int k = 0; k < 14; k++) {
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
    if (numCls && responds(numCls, "numberWithBool:"))
        dictSet(d, "enabled", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gEnabled));
    // copies: the write now happens on a bg queue while the UI may
    // keep mutating the live containers
    id dictCls = CLS("NSDictionary");
    if (gIgnored && dictCls && responds(dictCls, "dictionaryWithDictionary:"))
        dictSet(d, "ignored", M1(dictCls, "dictionaryWithDictionary:", gIgnored));
    if (gIgnoredForever && dictCls && responds(dictCls, "dictionaryWithDictionary:"))
        dictSet(d, "ignoredForever",
                M1(dictCls, "dictionaryWithDictionary:", gIgnoredForever));
    if (MCount(gSources) > 0) {
        id sarr = newArray();
        for (NSUInteger i = 0; i < MCount(gSources); i++) {
            id sd = MAt(gSources, i);
            arrAdd(sarr, (dictCls && isKind(sd, "NSDictionary") &&
                          responds(dictCls, "dictionaryWithDictionary:"))
                ? M1(dictCls, "dictionaryWithDictionary:", sd) : sd);
        }
        dictSet(d, "cachedSources", sarr);
    }
    if (gAppsLoadedAll && MCount(gApps) > 0) {
        // Persist app records so entering a source / updates after
        // restart shows data immediately, never an empty page.
        id arr = newArray();
        const char *akeys[14] = {"name","bundle","version","build","icon",
            "source","sourceAddress","download","downloads","developer","summary","installed",
            "installedVersion","installedBuild"};
        for (NSUInteger i = 0; i < MCount(gApps); i++) {
            id a0 = MAt(gApps, i);
            id a = newDict();
            for (int k = 0; k < 14; k++) {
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
    // Serial queue keeps last-save-wins ordering.
    static dispatch_queue_t saveQ = NULL;
    if (!saveQ) {
        void *fn = dlsym((void *)-2, "dispatch_queue_create");
        if (fn) saveQ = ((dispatch_queue_t (*)(const char *, void *))fn)(
            "lcsg.save", NULL);
    }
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
static BOOL rangeFound(Range_ r, id t) {
    return r.location != NS_NOT_FOUND && r.location <= strLen(t);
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
// 3 ignored this version, 4 permanently ignored (never remind)
// cached in the record ("state") after first compute; ignore changes
// clear it via recomputeCounts.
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
    if (MCount(gApps) > 0) { recomputeCounts(); savePrefs(); return; }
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
                         id developer, id summary, id appObj) {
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
                             id *downloadsOut) {
    const char *verKeys[] = {"version", "latestVersion", "appVersion",
        "versionString", "marketplaceVersion", "releaseVersion",
        "marketingVersion", "shortVersion", "versionName",
        "tag", "tagName", "releaseTag"};
    const char *buildKeys[] = {"buildVersion", "build", "buildNumber",
        "versionCode", "buildString"};
    const char *dlKeys[] = {"downloadURL", "downloadUrl", "download",
        "ipaURL", "url"};
    id ver = firstVersionField(a, verKeys, 12);
    id buildRaw = firstField(a, buildKeys, 5);
    id build = (buildRaw && isPlausibleBuild(buildRaw)) ? buildRaw : NULL;
    if (!ver && buildRaw && isPlausibleVersion(buildRaw) &&
        versionHasDot(buildRaw)) {
        ver = buildRaw; build = NULL;
    }
    id topVer = ver, topBuild = build;
    id topDownloads = newArray();
    collectDownloadFields(a, dlKeys, 5, topDownloads);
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
                collectDownloadFields(entry, dlKeys, 5, entryDownloads);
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
        appVersionFields(a, &ver, &build, &download, &downloads);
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
                     firstField(a, subKeys, 3), NULL);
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
        if (!data || MCount(data) > 8000000) continue;
        id obj = jsonFromData(data);
        if (!isKind(obj, "NSDictionary") || !dictGet(obj, "apps")) continue;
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
    if (!isKind(urls, "NSArray") || MCount(urls) == 0) {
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
    NSInteger cacheFiles = 0;
    if (fetchTotal > 0 && fetched >= fetchTotal) {
        // all live: cache scan would only re-parse duplicates
    } else {
    id caches = cachesPath();
    cacheFiles += scanCacheDir(pathJoin(caches, "AltStoreSourceCache"),
                               sourcesOut, appsOut, objsOut, installedMap);
    cacheFiles += scanCacheDir(pathJoin(caches, "LCSourceView"),
                               sourcesOut, appsOut, objsOut, installedMap);
    cacheFiles += scanCacheDir(pathJoin(documentsPath(), "AltStoreSourceCache"),
                               sourcesOut, appsOut, objsOut, installedMap);
    }
    // diagnostics origin string for the settings panel
    id origin = nsstr("\xe7\xbd\x91\xe7\xbb\x9c\xe6\x8b\x89\xe5\x8f\x96 "); // 网络拉取
    origin = M1(origin, "stringByAppendingString:", intString(fetched));
    origin = M1(origin, "stringByAppendingString:", nsstr("/"));
    origin = M1(origin, "stringByAppendingString:", intString(fetchTotal));
    origin = M1(origin, "stringByAppendingString:",
                nsstr(" \xc2\xb7 \xe7\xbc\x93\xe5\xad\x98 ")); // · 缓存
    origin = M1(origin, "stringByAppendingString:", intString(cacheFiles));
    if (gDataOrigin) MV(gDataOrigin, "release");
    gDataOrigin = retain(origin);
    gBgSources = sourcesOut; gBgApps = appsOut; gBgObjs = objsOut;
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, dataDoneCallback);
}
// Capture store state on the main thread, then run the reliable
// fetch+cache parse on a background queue.
static void startDataWork(void) {
    if (gLoading) return;
    gLoading = YES;
    id store = storeShared();
    id addresses = store ? M(store, "addresses") : NULL;
    if (!isKind(addresses, "NSArray") || MCount(addresses) == 0) {
        id defs = M(CLS("NSUserDefaults"), "standardUserDefaults");
        addresses = defs ? M1(defs, "objectForKey:", nsstr("LCAltStoreSourceURLs")) : NULL;
    }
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
    refreshInstalledFields(); // installed scan may have finished by now
    recomputeCounts();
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
    id addresses = M(store, "addresses");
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
        if (!name) name = nsstr("源");
        id icon = catalog ? asString(M(catalog, "icon")) : NULL;
        id apps = catalog ? M(catalog, "apps") : NULL;
        NSInteger count = isKind(apps, "NSArray") ? (NSInteger)MCount(apps) : 0;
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
    id addresses = M(store, "addresses");
    for (NSUInteger i = 0; i < MCount(addresses); i++) {
        id addr = MAt(addresses, i);
        id catalog = responds(store, "catalogFor:")
            ? M1(store, "catalogFor:", addr) : NULL;
        if (refresh || !catalog || !isKind(M(catalog, "apps"), "NSArray"))
            ((void (*)(id, SEL, id, BOOL))objc_msgSend)(
                store, S("load:refresh:"), addr, refresh);
    }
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
            S("parseAllApps:"), NULL, 0.05);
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
    id addresses = M(store, "addresses");
    if (!isKind(addresses, "NSArray")) return;
    id installedMap = installedMapFromStore(store);
    fillInstalledFromDisk(installedMap); // merge: store may miss guests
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
            appVersionFields(a, &ver, &build, &download, &downloads);
            addAppRecord(appsOut, objsOut, installedMap,
                         M(a, "name"), M(a, "bundleID"), ver,
                         build, M(a, "icon"), name, addr, download, downloads,
                         M(a, "developer"), M(a, "summary"), a);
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
        id addresses = M(store, "addresses");
        for (NSUInteger i = 0; i < MCount(addresses); i++)
            ((void (*)(id, SEL, id, BOOL))objc_msgSend)(
                store, S("load:refresh:"), MAt(addresses, i), YES);
        if (MCount(addresses)) { gDataLoaded = YES; return; }
    }
    startDataWork();
}

// ---- UI ----
static NSInteger gCols = 2;          // display scheme: 1/2/3/4 per row
static BOOL gWallOn = YES;
static BOOL gLayoutLoaded = NO;
static void loadLayoutOnce(void) {
    if (gLayoutLoaded) return;
    gLayoutLoaded = YES;
    id path = prefsPath();
    id cls = CLS("NSDictionary");
    id d = (cls && path && fileExists(path) && responds(cls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), path)
        : NULL;
    if (!d) return;
    id cols = dictGet(d, "cols");
    if (cols && responds(cols, "integerValue")) {
        NSInteger c = ((NSInteger (*)(id, SEL))objc_msgSend)(cols, S("integerValue"));
        if (c >= 1 && c <= 4) gCols = c;
    }
    id wall = dictGet(d, "wallpaper");
    if (wall && responds(wall, "boolValue")) gWallOn = MB(wall, "boolValue");
}
static void saveLayout(void) {
    // merge into prefs.plist alongside enabled/ignored
    ensurePrefsDir();
    id path = prefsPath();
    id cls = CLS("NSMutableDictionary");
    id d = (cls && path && fileExists(path) && responds(cls, "dictionaryWithContentsOfFile:"))
        ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("dictionaryWithContentsOfFile:"), path)
        : NULL;
    if (!d) d = newDict();
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithInteger:"))
        dictSet(d, "cols", ((id (*)(id, SEL, NSInteger))objc_msgSend)(
            numCls, S("numberWithInteger:"), gCols));
    if (numCls && responds(numCls, "numberWithBool:"))
        dictSet(d, "wallpaper", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), gWallOn));
    if (path && responds(d, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(d, S("writeToFile:atomically:"), path, YES);
}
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
// 1 = source page, 0 = other, -1 = unknown
static NSInteger pageState(void) {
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
    id c1 = M(colorRGBA(1, 1, 1, dark ? 0.22 : 0.38), "CGColor");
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
    // hsv -> rgb, sat 0.45 val 0.9, then lighten/darken like App grid
    CGFloat c = 0.45 * 0.9, x = c * (1 - (hue * 6 - (NSInteger)(hue * 6) > 0.5
        ? (hue * 6 - (NSInteger)(hue * 6) - 0.5) * 2
        : 1 - (hue * 6 - (NSInteger)(hue * 6)) * 2));
    if (x < 0) x = 0; if (x > c) x = c;
    CGFloat m = 0.9 - c, r = m, g = m, b = m;
    NSInteger seg = (NSInteger)(hue * 6) % 6;
    if (seg == 0) { r += c; g += x; } else if (seg == 1) { r += x; g += c; }
    else if (seg == 2) { g += c; b += x; } else if (seg == 3) { g += x; b += c; }
    else if (seg == 4) { r += x; b += c; } else { r += c; b += x; }
    if (dark) { r *= 0.45; g *= 0.45; b *= 0.45; }
    else { r += (1 - r) * 0.5; g += (1 - g) * 0.5; b += (1 - b) * 0.5; }
    return colorRGBA(r, g, b, hasWall ? 0.35 : 0.55);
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
// icon download cache (bg fetch, main-thread cache fill)
static id gIconPending = NULL; // url -> UIImage fetched
static id gIconFailed = NULL; // url -> NSNumber time of last failure
static void iconDoneCallback(void *ctx) {
    (void)ctx;
    gIconFetchScheduled = NO;
    if (!gIconCache) gIconCache = retain(newDict());
    BOOL gotNew = NO;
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
    if (gotNew && pageState() == 1 && gEnabled && !gNativeMode)
        rebuildContent();
}
static BOOL gIconFetchArmed = NO; // manual refresh only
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
static void iconSlotCallback(void *ctx, unsigned long i) {
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id urls = ((id *)ctx)[0];
    id *slots = (id *)((void **)ctx)[1];
    id u = MAt(urls, i);
    id data = u ? fetchURLData(u) : NULL;
    if (data && u) {
        id dp = iconDiskPath(u);
        id fm = M(CLS("NSFileManager"), "defaultManager");
        id dir = pathJoin(prefsDir(), "icons");
        if (fm && dir && responds(fm, "createDirectoryAtPath:withIntermediateDirectories:attributes:error:"))
            ((BOOL (*)(id, SEL, id, BOOL, id, id *))objc_msgSend)(fm,
                S("createDirectoryAtPath:withIntermediateDirectories:attributes:error:"),
                dir, YES, NULL, NULL);
        if (dp && responds(data, "writeToFile:atomically:"))
            ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(
                data, S("writeToFile:atomically:"), dp, YES);
    }
    id img = NULL;
    if (data && MCount(data) <= 4000000) {
        id cls = CLS("UIImage");
        img = (cls && responds(cls, "imageWithData:"))
            ? ((id (*)(id, SEL, id))objc_msgSend)(cls, S("imageWithData:"), data) : NULL;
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
        if (!gManualRefreshing) gIconFetchArmed = NO;
        return;
    }
    if (!gIconFetchArmed && !gManualRefreshing) return; // cache only
    if (gIconFetchScheduled) return;
    gIconFetchScheduled = YES;
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    id retained = retain(urls);
    if (q) dispatch_async_f(q, retained, iconWorkCallback);
    else iconWorkCallback(retained);
}
static id iconForURL(id url, id *missingOut) {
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

static id makeButton(id parent, CGRect frame, const char *action, NSInteger tag) {
    id cls = CLS("UIButton");
    if (!cls || !responds(cls, "buttonWithType:")) return NULL;
    id btn = ((id (*)(id, SEL, NSInteger))objc_msgSend)(cls, S("buttonWithType:"), 1);
    if (!btn) return NULL;
    MVRect(btn, "setFrame:", frame);
    MVL(btn, "setTag:", tag);
    if (action && responds(btn, "addTarget:action:forControlEvents:"))
        ((void (*)(id, SEL, id, SEL, NSUInteger))objc_msgSend)(
            btn, S("addTarget:action:forControlEvents:"), gHelper, S(action), 64);
    if (parent) MV1(parent, "addSubview:", btn);
    return btn;
}
// Chrome (header buttons / search / pills): glass white only works
// over wallpaper. Without wallpaper the overlay is systemBackground
// (white in light mode) and white-alpha buttons/borders vanished.
static id chromeBg(BOOL hasWall, BOOL dark) {
    if (hasWall) return colorRGBA(1, 1, 1, 0.45);
    id c = M(CLS("UIColor"), "secondarySystemBackgroundColor");
    return c ? c : colorRGBA(dark ? 0.18 : 0.94, dark ? 0.18 : 0.94,
                             dark ? 0.2 : 0.96, 1.0);
}
static id chromeBorder(BOOL hasWall, BOOL dark) {
    if (hasWall) return colorRGBA(1, 1, 1, 0.55);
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
        : chromeBg(hasWall, NO));
    if (responds(btn, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitleColor:forState:"),
            filled ? M(CLS("UIColor"), "whiteColor") : labelColor(), 0);
    id layer = M(btn, "layer");
    if (layer) {
        MVD(layer, "setCornerRadius:", MRect(btn, "frame").size.height / 2);
        MVD(layer, "setBorderWidth:", 1);
        id cg = M(chromeBorder(hasWall, NO), "CGColor");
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
            if (seenUpdateBundles) {
                id bundle = dictGet(a, "bundle");
                if (bundle && M1(seenUpdateBundles, "objectForKey:", bundle))
                    continue;
                if (bundle && responds(seenUpdateBundles, "setObject:forKey:"))
                    ((void (*)(id, SEL, id, id))objc_msgSend)(
                        seenUpdateBundles, S("setObject:forKey:"), nsstr("1"), bundle);
            }
            if (gSourceFilter) {
                id src = dictGet(a, "source");
                if (!src || !((BOOL (*)(id, SEL, id))objc_msgSend)(
                        src, S("isEqualToString:"), gSourceFilter))
                    continue;
            }
            if (!queryMatches(a)) continue;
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
    loadPrefsOnce();
    loadLayoutOnce();
    computeVisible();
    clearSubviews(gContentScroll);
    CGRect b = MRect(gOverlay, "bounds");
    CGFloat width = b.size.width;
    BOOL dark = isDarkMode(gOverlay);
    BOOL hasWall = cachedWallpaper() != NULL;
    // Home: one source per row (horizontal bar cards).
    // Inside a source / search / updates: 1/2/3/4 per row as chosen
    // in settings; one per row is a horizontal bar card and stays
    // one per row in landscape, other schemes add two columns.
    NSInteger cols = (gMode == 0) ? 1
        : (gCols == 1) ? 1
        : (width > b.size.height) ? gCols + 2 : gCols;
    if (cols < 1) cols = 1;
    CGFloat gap = 12, margin = 16;
    CGFloat cardW = (width - margin * 2 - gap * (cols - 1)) / cols;
    BOOL narrow = (gMode == 1 && cols >= 3);
    BOOL bar = (cols == 1); // source home, or apps one-per-row
    // Taller cards so name/source/version can wrap in full
    // (no ellipsis) in every scheme: 1, 2, 3 and 4 per row.
    CGFloat cardH = bar ? 92 : narrow ? 164 : 128;
    id missing = newArray();
    NSUInteger total = MCount(gVisible);
    NSUInteger render = total > 120 ? 120 : total;
    for (NSUInteger vi = 0; vi < render; vi++) {
        id num = MAt(gVisible, vi);
        NSInteger idx = num ? ((NSInteger (*)(id, SEL))objc_msgSend)(num, S("integerValue")) : -1;
        if (idx < 0) continue;
        NSInteger col = (NSInteger)vi % cols;
        NSInteger row = (NSInteger)vi / cols;
        CGRect frame = rectMake(margin + col * (cardW + gap),
                                gContentTop + 8 + row * (cardH + gap), cardW, cardH);
        id card = makeButton(gContentScroll, frame, "cardTapped:", idx);
        if (!card) continue;
        id name = NULL, sub = NULL, verText = NULL, iconURL = NULL;
        NSInteger st = -1;
        if (gMode == 0) {
            id s = MAt(gSources, (NSUInteger)idx);
            name = dictGet(s, "name");
            iconURL = dictGet(s, "icon");
            if ((!iconURL || strLen(asString(iconURL)) == 0) && name) {
                for (NSUInteger ai = 0; ai < MCount(gApps); ai++) {
                    id a = MAt(gApps, ai);
                    id src = dictGet(a, "source");
                    if (src && responds(src, "isEqualToString:") &&
                        ((BOOL (*)(id, SEL, id))objc_msgSend)(
                            src, S("isEqualToString:"), name)) {
                        iconURL = dictGet(a, "icon");
                        if (iconURL && strLen(asString(iconURL)) > 0) break;
                    }
                }
            }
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
            st = appState(a);
            // One-per-row bar: just the version number itself
            // (e.g. "2.0.1"), no labels to truncate.
            verText = (narrow || bar) ? versionLineCompact(a, st)
                                      : versionLine(a, st);
        }
        MV1(card, "setBackgroundColor:", tintForName(name, dark, hasWall));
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
            id img = iconForURL(iconURL, &missing);
            if (img) MV1(iv, "setImage:", img);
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
                                : rectMake(cardW - 134, (cardH - 44) / 2, 118, 44),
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
        // long press (ignore update) in apps mode
        if (gMode == 1) {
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
                            lp, S("setMinimumPressDuration:"), 0.5);
                    MV1(card, "addGestureRecognizer:", lp);
                }
            }
        }
    }
    NSInteger rows = render ? (NSInteger)((render + cols - 1) / cols) : 0;
    CGFloat contentH = gContentTop + 8 + rows * (cardH + gap) + 120;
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
                           rectMake(16, gContentTop + 40, width - 32, 24), 14, NO, secondaryColor());
        if (responds(lbl, "setTextAlignment:")) MVL(lbl, "setTextAlignment:", 1);
        // taller than viewport so pull-to-refresh works empty too
        contentH = b.size.height + 1;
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
}

// ---- panels (settings / detail) ----
static id makePanel(CGFloat height) {
    id view = hostView();
    if (!view) return NULL;
    CGRect b = MRect(view, "bounds");
    if (!gPanelView) {
        id cls = CLS("UIView");
        gPanelView = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"), b)) : NULL;
    }
    if (!gPanelView) return NULL;
    clearSubviews(gPanelView);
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
    if (!panel) return NULL;
    BOOL dark = isDarkMode(view);
    MV1(panel, "setBackgroundColor:", dark
        ? colorRGBA(0.12, 0.12, 0.14, 0.97) : colorRGBA(1, 1, 1, 0.97));
    id layer = M(panel, "layer");
    if (layer) MVD(layer, "setCornerRadius:", 20);
    MVB(panel, "setClipsToBounds:", YES);
    MV1(gPanelView, "addSubview:", panel);
    MVB(gPanelView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gPanelView);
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
        id f = fontOf(15, NO);
        if (lbl && f) MV1(lbl, "setFont:", f);
        fullButtonTitle(btn);
        id layer = M(btn, "layer");
        if (layer) MVD(layer, "setCornerRadius:", 12);
        MVB(btn, "setClipsToBounds:", YES);
    }
    return btn;
}
static void showSettings(void);
static void showDetail(NSInteger idx) {
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    gSelectedApp = idx;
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
    id summary = dictGet(a, "summary");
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
    panelButton(panel, nsstr("\xe5\x85\xb3\xe9\x97\xad"), y, "panelClose:", 0); // 关闭
}
// Update menu (tap in updates list / long-press): update /
// ignore this version / ignore forever / cancel.
static void showIgnoreMenu(NSInteger idx) {
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    gSelectedApp = idx;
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
    panelButton(panel, nsstr("\xe5\x8f\x96\xe6\xb6\x88"), y, "panelClose:", 0); // 取消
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
    MV1(btn, "setBackgroundColor:",
        M(CLS("UIColor"), "secondarySystemBackgroundColor"));
    if (responds(btn, "setTitle:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitle:forState:"), title, 0);
    if (responds(btn, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            btn, S("setTitleColor:forState:"), labelColor(), 0);
    id img = symbolImage(symbol);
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
static void showSettings(void) {
    loadPrefsOnce();
    loadLayoutOnce();
    // Diagnostics must show real current/latest: re-match against a
    // fresh disk-first installed scan before building the panel.
    if (MCount(gApps) > 0) refreshInstalledFields();
    id panel = makePanel(572);
    if (!panel) return;
    CGRect pb = MRect(panel, "bounds");
    CGFloat pw = pb.size.width;
    id tLbl = makeLabel(panel, nsstr("\xe6\xba\x90\xe9\xa1\xb5\xe9\x9d\xa2\xe8\xae\xbe\xe7\xbd\xae"), // 源页面设置
                        rectMake(16, 14, pw - 32, 24), 16, YES, labelColor());
    if (responds(tLbl, "setTextAlignment:")) MVL(tLbl, "setTextAlignment:", 1);
    addSwitchRow(panel, "square.grid.2x2",
                 nsstr("\xe7\xbd\x91\xe6\xa0\xbc\xe6\xa8\xa1\xe5\xbc\x8f"), // 网格模式
                 52, gEnabled, "gridSwitchChanged:");
    addSwitchRow(panel, "photo",
                 nsstr("\xe5\xa3\x81\xe7\xba\xb8"), // 壁纸
                 96, gWallOn, "wallSwitchChanged:");
    addRowIcon(panel, "rectangle.grid.2x2", 140);
    makeLabel(panel, nsstr("\xe6\x98\xbe\xe7\xa4\xba\xe6\x96\xb9\xe6\xa1\x88"), // 显示方案
              rectMake(48, 140, 200, 32), 15, NO, labelColor());
    {
        const char *titles[4] = {
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\x80\xe4\xb8\xaa", // 一行一个
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\xa4\xe4\xb8\xaa", // 一行两个
            "\xe4\xb8\x80\xe8\xa1\x8c\xe4\xb8\x89\xe4\xb8\xaa", // 一行三个
            "\xe4\xb8\x80\xe8\xa1\x8c\xe5\x9b\x9b\xe4\xb8\xaa"}; // 一行四个
        CGFloat segW = (pw - 32 - 24) / 4;
        for (NSInteger i = 0; i < 4; i++) {
            NSInteger cols = i + 1;
            id seg = makeButton(panel,
                rectMake(16 + i * (segW + 8), 178, segW, 36), "colsTapped:", cols);
            if (!seg) continue;
            BOOL sel = (gCols == cols);
            MV1(seg, "setBackgroundColor:", sel
                ? M(CLS("UIColor"), "systemBlueColor")
                : M(CLS("UIColor"), "secondarySystemBackgroundColor"));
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
    NSInteger igCount = (NSInteger)MCount(gIgnored);
    NSInteger igForeverCount = (NSInteger)MCount(gIgnoredForever);
    id numCls = CLS("NSNumber");
    id igStr = numCls ? M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
        numCls, S("numberWithInteger:"), igCount), "description") : nsstr("0");
    id igFStr = numCls ? M(((id (*)(id, SEL, NSInteger))objc_msgSend)(
        numCls, S("numberWithInteger:"), igForeverCount), "description") : nsstr("0");
    // Restore this-version ignores and permanent ignores separately.
    // No native/manage/add rows: turn grid mode off to use native.
    id igTitle = nsstr("\xe6\x81\xa2\xe5\xa4\x8d\xe6\x9c\xac\xe6\xac\xa1\xe5\xbf\xbd\xe7\x95\xa5\xef\xbc\x88");
    igTitle = M1(igTitle, "stringByAppendingString:", igStr);
    igTitle = M1(igTitle, "stringByAppendingString:", nsstr("\xef\xbc\x89"));
    addIconButton(panel, igTitle, "arrow.uturn.backward",
                  rectMake(16, 226, pw - 32, 44), "clearIgnored:", 1);
    id igFTitle = nsstr("\xe6\x81\xa2\xe5\xa4\x8d\xe6\xb0\xb8\xe4\xb9\x85\xe5\xbf\xbd\xe7\x95\xa5\xef\xbc\x88");
    igFTitle = M1(igFTitle, "stringByAppendingString:", igFStr);
    igFTitle = M1(igFTitle, "stringByAppendingString:", nsstr("\xef\xbc\x89"));
    addIconButton(panel, igFTitle, "arrow.uturn.backward",
                  rectMake(16, 282, pw - 32, 44), "clearIgnored:", 2);
    {   // diagnostics: source/app/installed/matched/update + origin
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
        if (gDataOrigin) {
            diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
            diag = M1(diag, "stringByAppendingString:", gDataOrigin);
        }
        {   // matched sample (prefer Reloc): current vs latest + state.
            // Among Reloc records pick the most informative one:
            // update state first, then matched, then highest latest.
            id sample = NULL;
            NSInteger sampleScore = -1;
            for (NSUInteger i = 0; i < MCount(gApps); i++) {
                id a = MAt(gApps, i);
                id nm = dictGet(a, "name");
                BOOL isReloc = nm &&
                    responds(nm, "localizedCaseInsensitiveContainsString:") &&
                    ((BOOL (*)(id, SEL, id))objc_msgSend)(nm,
                        S("localizedCaseInsensitiveContainsString:"),
                        nsstr("Reloc"));
                if (!isReloc && sampleScore >= 100) continue;
                if (!isReloc &&
                    !nonEmptyStr(dictGet(a, "installedVersion"))) continue;
                NSInteger score = isReloc ? 100 : 0;
                if (appState(a) == 2) score += 40;
                if (nonEmptyStr(dictGet(a, "installedVersion"))) score += 20;
                if (score > sampleScore ||
                    (score == sampleScore && sample &&
                     compareVersionBuild(dictGet(a, "version"),
                         dictGet(a, "build"), dictGet(sample, "version"),
                         dictGet(sample, "build")) > 0)) {
                    sample = a;
                    sampleScore = score;
                }
            }
            if (sample) {
                diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
                diag = M1(diag, "stringByAppendingString:",
                    nsstr("\xe6\xa0\xb7\xe6\x9c\xac ")); // 样本
                diag = M1(diag, "stringByAppendingString:",
                    dictGet(sample, "name") ? dictGet(sample, "name") : nsstr("?"));
                diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
                diag = M1(diag, "stringByAppendingString:",
                    nsstr("\xe5\xbd\x93\xe5\x89\x8d ")); // 当前
                diag = M1(diag, "stringByAppendingString:",
                    nonEmptyStr(dictGet(sample, "installedVersion"))
                        ? dictGet(sample, "installedVersion") : nsstr("-"));
                diag = M1(diag, "stringByAppendingString:", nsstr("("));
                diag = M1(diag, "stringByAppendingString:",
                    nonEmptyStr(dictGet(sample, "installedBuild"))
                        ? dictGet(sample, "installedBuild") : nsstr("-"));
                diag = M1(diag, "stringByAppendingString:", nsstr(") "));
                diag = M1(diag, "stringByAppendingString:",
                    nonEmptyStr(dictGet(sample, "installedOrigin"))
                        ? dictGet(sample, "installedOrigin") : nsstr("-"));
                diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
                diag = M1(diag, "stringByAppendingString:",
                    nsstr("\xe6\x9c\x80\xe6\x96\xb0 ")); // 最新
                diag = M1(diag, "stringByAppendingString:",
                    nonEmptyStr(dictGet(sample, "version"))
                        ? dictGet(sample, "version") : nsstr("-"));
                diag = M1(diag, "stringByAppendingString:", nsstr("("));
                diag = M1(diag, "stringByAppendingString:",
                    nonEmptyStr(dictGet(sample, "build"))
                        ? dictGet(sample, "build") : nsstr("-"));
                diag = M1(diag, "stringByAppendingString:", nsstr(") st="));
                diag = M1(diag, "stringByAppendingString:",
                          intString(appState(sample)));
                if (nonEmptyStr(dictGet(sample, "bundle"))) {
                    diag = M1(diag, "stringByAppendingString:", nsstr("\n"));
                    diag = M1(diag, "stringByAppendingString:",
                              dictGet(sample, "bundle"));
                }
            }
        }
        // Panel height adapts (572, clamped to screen): diagnostics
        // get every line, unlimited lines, never truncated.
        CGFloat diagH = pb.size.height - 338 - 64;
        if (diagH < 66) diagH = 66;
        id dl = makeLabel(panel, diag, rectMake(16, 338, pw - 32, diagH),
                          12, NO, secondaryColor());
        fullText(dl, 0);
    }
    addIconButton(panel, nsstr("\xe5\x85\xb3\xe9\x97\xad"), "xmark",
                  rectMake(16, pb.size.height - 56, pw - 32, 44),
                  "panelClose:", 0);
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

// ---- refresh / overlay ----
static void hideOverlay(void) {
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
            MV1(gFloatBtn, "setBackgroundColor:", chromeBg(NO, NO));
            MV1(gFloatBtn, "setTintColor:", labelColor());
            id layer = M(gFloatBtn, "layer");
            if (layer) {
                MVD(layer, "setCornerRadius:", 22);
                MVD(layer, "setBorderWidth:", 1);
                id cg = M(chromeBorder(gWallOn, NO), "CGColor");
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
    if (gRefreshing) return;
    loadPrefsOnce();
    loadLayoutOnce();
    if (guestForeground()) return;
    NSInteger state = pageState();
    id view = hostView();
    if (state != 1 || !view) {
        hideOverlay();
        if (gFloatBtn) MVB(gFloatBtn, "setHidden:", YES);
        return;
    }
    if (!gEnabled || gNativeMode) {
        if (gOverlay) MVB(gOverlay, "setHidden:", YES); // keep settings panel if open
        showFloatBtn(view);
        if (gPanelView && !MB(gPanelView, "isHidden"))
            MV1(view, "bringSubviewToFront:", gPanelView);
        return;
    }
    if (gFloatBtn) MVB(gFloatBtn, "setHidden:", YES);
    loadCachedData(); // entry: cache only, no auto load/fetch
    CGRect bounds = MRect(view, "bounds");
    if (bounds.size.width <= 0) return;
    // Skip full rebuild when nothing visible changed (hooks fire often).
    if (gOverlay && M(gOverlay, "superview") == view &&
        !MB(gOverlay, "isHidden") && gLastHostView == view &&
        gBuiltW == bounds.size.width && gBuiltH == bounds.size.height &&
        gBuiltMode == gMode && gBuiltFilter == gFilter &&
        gBuiltDataVersion == gDataVersion && gBuiltCols == gCols &&
        gBuiltManual == gManualRefreshing &&
        gBuiltWall == gWallOn &&
        ((gBuiltQuery == gQuery) || (gBuiltQuery && gQuery &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(gBuiltQuery, S("isEqualToString:"), gQuery))) &&
        ((gBuiltSourceFilter == gSourceFilter) || (gBuiltSourceFilter && gSourceFilter &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(gBuiltSourceFilter, S("isEqualToString:"), gSourceFilter)))) {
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
            MVL(gWallView, "setContentMode:", 2);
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
            MV1(gShadeView, "setBackgroundColor:", colorRGBA(0, 0, 0, 0.12));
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
        MV1(gOverlay, "setBackgroundColor:", M(CLS("UIColor"), "systemBackgroundColor"));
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
        if (gMode == 0 && gManualRefreshing) {
            MVB(leftBtn, "setEnabled:", NO);
            id spCls = CLS("UIActivityIndicatorView");
            id spinner = spCls ? M(spCls, "alloc") : NULL;
            if (spinner && responds(spinner, "initWithActivityIndicatorStyle:"))
                spinner = ((id (*)(id, SEL, NSInteger))objc_msgSend)(
                    spinner, S("initWithActivityIndicatorStyle:"), 100); // medium
            if (spinner) {
                MVRect(spinner, "setFrame:", rectMake((rowH - 24) / 2, (rowH - 24) / 2, 24, 24));
                MV1(spinner, "setColor:", labelColor());
                MVB(spinner, "setHidesWhenStopped:", YES);
                MV1(leftBtn, "addSubview:", spinner);
                MV(spinner, "startAnimating");
                MV(spinner, "release");
            }
        } else {
            id leftSym = symbolImage(gMode == 1 ? "chevron.left" : "arrow.clockwise");
            if (leftSym && responds(leftBtn, "setImage:forState:"))
                ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
                    leftBtn, S("setImage:forState:"), leftSym, 0);
            else stylePill(leftBtn, nsstr(gMode == 1 ? "\xe2\x80\xb9" : "\xe2\x86\xbb"), NO);
        }
        MV1(leftBtn, "setBackgroundColor:", chromeBg(wall != NULL, dark));
        MV1(leftBtn, "setTintColor:", labelColor());
        id ll = M(leftBtn, "layer");
        if (ll) {
            MVD(ll, "setCornerRadius:", rowH / 2);
            MVD(ll, "setBorderWidth:", 1);
            id cg = M(chromeBorder(gWallOn, NO), "CGColor");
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
            id cg = M(chromeBorder(gWallOn, NO), "CGColor");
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
    // Cards start below the header via gContentTop in rebuild.
    CGFloat contentY = searchY + 58;
    gContentTop = contentY;
    if (!gContentScroll) {
        id cls = CLS("UIScrollView");
        gContentScroll = cls ? retain(((id (*)(id, SEL, CGRect))objc_msgSend)(
            M(cls, "alloc"), S("initWithFrame:"),
            bounds)) : NULL;
        if (gContentScroll) {
            MVB(gContentScroll, "setShowsVerticalScrollIndicator:", NO);
            MVB(gContentScroll, "setBounces:", YES);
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
                if (responds(gContentScroll, "setRefreshControl:"))
                    MV1(gContentScroll, "setRefreshControl:", rc);
            }
        }
    }
    if (gContentScroll) {
        if (M(gContentScroll, "superview") != gOverlay)
            MV1(gOverlay, "addSubview:", gContentScroll);
        MVRect(gContentScroll, "setFrame:", bounds);
        MVB(gContentScroll, "setHidden:", NO);
        // pull-to-refresh everywhere incl. updates page / empty
        // state: reassert bounce + refresh control every refresh
        MVB(gContentScroll, "setBounces:", YES);
        MVB(gContentScroll, "setAlwaysBounceVertical:", YES);
        MVB(gContentScroll, "setUserInteractionEnabled:", YES);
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
            MV1(rcNow, "setTintColor:", labelColor());
        }
        // content scroll on top of wallpaper/shade for gestures,
        // header/search/updates back on top of it
        MV1(gOverlay, "bringSubviewToFront:", gContentScroll);
        if (gHeaderView) MV1(gOverlay, "bringSubviewToFront:", gHeaderView);
        if (gSearchField) MV1(gOverlay, "bringSubviewToFront:", gSearchField);
        if (gSearchPlaceholder) MV1(gOverlay, "bringSubviewToFront:", gSearchPlaceholder);
        if (gUpdatesBtn) MV1(gOverlay, "bringSubviewToFront:", gUpdatesBtn);
    }
    gBuiltW = bounds.size.width;
    gBuiltH = bounds.size.height;
    gBuiltMode = gMode; gBuiltFilter = gFilter; gBuiltManual = gManualRefreshing;
    gBuiltDataVersion = gDataVersion; gBuiltCols = gCols; gBuiltWall = gWallOn;
    gLastHostView = view;
    if (gBuiltQuery) MV(gBuiltQuery, "release");
    gBuiltQuery = retain(gQuery);
    if (gBuiltSourceFilter) MV(gBuiltSourceFilter, "release");
    gBuiltSourceFilter = retain(gSourceFilter);
    rebuildContent();
    MV1(view, "bringSubviewToFront:", gOverlay);
    if (gPanelView && !MB(gPanelView, "isHidden"))
        MV1(view, "bringSubviewToFront:", gPanelView);
    gRefreshing = NO;
}
static void refresh(void) {
    id txn = CLS("CATransaction");
    BOOL wrapped = txn && responds(txn, "begin") && responds(txn, "commit");
    if (wrapped) {
        MV(txn, "begin");
        if (responds(txn, "setDisableActions:")) MVB(txn, "setDisableActions:", YES);
    }
    refreshInner();
    if (wrapped) MV(txn, "commit");
}

// ---- actions ----
static NSInteger senderTag(id sender) {
    return (sender && responds(sender, "tag"))
        ? ((NSInteger (*)(id, SEL))objc_msgSend)(sender, S("tag")) : -1;
}
static void callBrowser(const char *sel) {
    id browser = findBrowser();
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    if (browser && responds(browser, sel)) {
        MV(browser, sel);
    } else {
        // reveal original page so its own buttons are reachable
        gNativeMode = YES;
        refresh();
    }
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
    while (vc && M(vc, "presentedViewController"))
        vc = M(vc, "presentedViewController");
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
static id githubRawVariant(id u) {
    id host = u ? M(u, "host") : NULL;
    if (!strEq(host, "github.com") && !strEq(host, "www.github.com"))
        return NULL;
    id path = M(u, "path");
    if (!path || !responds(path, "componentsSeparatedByString:"))
        return NULL;
    id comps = M1(path, "componentsSeparatedByString:", nsstr("/"));
    // ["", owner, repo, "blob"|"raw", branch, file...]
    if (MCount(comps) < 6) return NULL;
    id kind = MAt(comps, 3);
    if (!strEq(kind, "blob") && !strEq(kind, "raw")) return NULL;
    id out = M(CLS("NSMutableString"), "string");
    if (!out) return NULL;
    MV1(out, "appendString:", nsstr("https://raw.githubusercontent.com/"));
    MV1(out, "appendString:", MAt(comps, 1));
    MV1(out, "appendString:", nsstr("/"));
    MV1(out, "appendString:", MAt(comps, 2));
    for (NSUInteger i = 4; i < MCount(comps); i++) {
        MV1(out, "appendString:", nsstr("/"));
        MV1(out, "appendString:", MAt(comps, i));
    }
    id query = M(u, "query");
    if (query && strLen(query) > 0) {
        MV1(out, "appendString:", nsstr("?"));
        MV1(out, "appendString:", query);
    }
    return resolveURLString(out, NULL);
}
static void addCandidateURL(id arr, id u) {
    if (!arr || !u) return;
    id cur = asString(u);
    if (!cur) return;
    for (NSUInteger i = 0; i < MCount(arr); i++) {
        id old = asString(MAt(arr, i));
        if (old && responds(old, "isEqualToString:") &&
            ((BOOL (*)(id, SEL, id))objc_msgSend)(
                old, S("isEqualToString:"), cur))
            return;
    }
    arrAdd(arr, u);
}
// ---- GitHub release link variants ----
// Sources often publish a release URL whose tag/file name does
// not match the actual GitHub release (tag "1.0.7" vs "v1.0.7",
// file "App_1.0.5.ipa" vs "App_1.0.7.ipa"), so every candidate
// 404s. Generate variants: tag with/without the v prefix, and
// file-name version replaced (installed->latest, latest<->vLatest),
// including tag+file combinations. Original stays first.
static id cleanVerStr(id v) {
    const char *u = utf8Of(v);
    if (!u) return NULL;
    while (*u == ' ' || *u == '\t') u++;
    if ((*u == 'v' || *u == 'V') && u[1] >= '0' && u[1] <= '9') u++;
    char buf[64]; int n = 0;
    for (; u[n] && n < 63; n++) {
        char c = u[n];
        if (c == ' ' || c == '(' || c == '\t') break;
        buf[n] = c;
    }
    buf[n] = 0;
    if (n == 0 || buf[0] < '0' || buf[0] > '9') return NULL;
    return nsstr(buf);
}
static id replaceAllStr(id s, id from, id to) {
    if (!s || !from || !to || strLen(from) == 0) return s;
    if (!responds(s, "stringByReplacingOccurrencesOfString:withString:"))
        return s;
    return ((id (*)(id, SEL, id, id))objc_msgSend)(
        s, S("stringByReplacingOccurrencesOfString:withString:"), from, to);
}
static id joinComps(id comps, NSUInteger count) {
    id out = M(CLS("NSMutableString"), "string");
    if (!out) return NULL;
    for (NSUInteger i = 0; i < count; i++) {
        if (i > 0) MV1(out, "appendString:", nsstr("/"));
        id c = MAt(comps, i);
        if (c) MV1(out, "appendString:", c);
    }
    return out;
}
static void addGithubReleaseVariants(id arr, id u, id latestVer,
                                     id installedVer) {
    id host = u ? M(u, "host") : NULL;
    if (!strEq(host, "github.com") && !strEq(host, "www.github.com"))
        return;
    id path = M(u, "path");
    if (!path || !responds(path, "componentsSeparatedByString:"))
        return;
    id comps = M1(path, "componentsSeparatedByString:", nsstr("/"));
    // ["", owner, repo, "releases", "download", tag, file...]
    if (MCount(comps) < 7) return;
    if (!strEq(MAt(comps, 3), "releases") ||
        !strEq(MAt(comps, 4), "download")) return;
    id tag = MAt(comps, 5);
    id file = joinComps(comps, 0); // placeholder, rebuilt below
    {
        id tail = newArray();
        for (NSUInteger i = 6; i < MCount(comps); i++)
            arrAdd(tail, MAt(comps, i));
        file = joinComps(tail, MCount(tail));
    }
    if (!tag || !file || strLen(file) == 0) return;
    id latest = cleanVerStr(latestVer);
    id installed = cleanVerStr(installedVer);
    id tagVer = cleanVerStr(tag);
    id vLatest = latest ? M1(nsstr("v"), "stringByAppendingString:", latest) : NULL;
    id vInstalled = installed ? M1(nsstr("v"), "stringByAppendingString:", installed) : NULL;
    // Tag variants: toggle v prefix; "latest" -> version tags.
    id tagVars = newArray();
    arrAdd(tagVars, tag);
    const char *tu = utf8Of(tag);
    if (tu && (tu[0] == 'v' || tu[0] == 'V') &&
        tu[1] >= '0' && tu[1] <= '9')
        arrAdd(tagVars, nsstr(tu + 1));
    else if (tu && tu[0] >= '0' && tu[0] <= '9')
        arrAdd(tagVars, M1(nsstr("v"), "stringByAppendingString:", tag));
    if (strEq(tag, "latest")) {
        if (vLatest) arrAdd(tagVars, vLatest);
        if (latest) arrAdd(tagVars, latest);
    }
    if (latest && tagVer && !strEq(tagVer, utf8Of(latest) ? utf8Of(latest) : "")) {
        arrAdd(tagVars, vLatest);
        arrAdd(tagVars, latest);
    }
    // File-name variants: version string replacements.
    id fileVars = newArray();
    arrAdd(fileVars, file);
    id froms[6] = {vLatest, latest, vInstalled, installed, tag, tagVer};
    id tos[6] = {latest, vLatest, vLatest, latest, vLatest, latest};
    for (int i = 0; i < 6; i++) {
        if (!froms[i] || !tos[i]) continue;
        if (strEq(froms[i], utf8Of(tos[i]) ? utf8Of(tos[i]) : "")) continue;
        id f2 = replaceAllStr(file, froms[i], tos[i]);
        if (f2 && !strEq(f2, utf8Of(file) ? utf8Of(file) : ""))
            arrAdd(fileVars, f2);
    }
    // Also installed->vLatest directly.
    if (installed && vLatest) {
        id f2 = replaceAllStr(file, installed, vLatest);
        if (f2 && !strEq(f2, utf8Of(file) ? utf8Of(file) : ""))
            arrAdd(fileVars, f2);
    }
    id query = M(u, "query");
    for (NSUInteger ti = 0; ti < MCount(tagVars); ti++) {
        for (NSUInteger fi = 0; fi < MCount(fileVars); fi++) {
            if (ti == 0 && fi == 0) continue; // original already added
            id out = M(CLS("NSMutableString"), "string");
            if (!out) continue;
            MV1(out, "appendString:", nsstr("https://github.com/"));
            MV1(out, "appendString:", MAt(comps, 1));
            MV1(out, "appendString:", nsstr("/"));
            MV1(out, "appendString:", MAt(comps, 2));
            MV1(out, "appendString:", nsstr("/releases/download/"));
            MV1(out, "appendString:", MAt(tagVars, ti));
            MV1(out, "appendString:", nsstr("/"));
            MV1(out, "appendString:", MAt(fileVars, fi));
            if (query && strLen(query) > 0) {
                MV1(out, "appendString:", nsstr("?"));
                MV1(out, "appendString:", query);
            }
            addCandidateURL(arr, resolveURLString(out, NULL));
        }
    }
}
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
    if (M(gToastView, "superview") != view) {
        MV(gToastView, "removeFromSuperview");
        MV1(view, "addSubview:", gToastView);
    }
    MVB(gToastView, "setHidden:", NO);
    MV1(view, "bringSubviewToFront:", gToastView);
}
static void hideToast(void) {
    if (gToastView) MVB(gToastView, "setHidden:", YES);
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
    refreshInstalledFields();
    recomputeCounts();
    gDataVersion++;
    refresh();
}
static void helperSilentHideToast(id self, SEL cmd, id timer) {
    (void)self; (void)cmd; (void)timer;
    if (gSilentTimer) { MV(gSilentTimer, "release"); gSilentTimer = NULL; }
    hideToast();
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
static BOOL startSilentUpdate(id appObj, id name) {
    id up = silentUpdater();
    if (!up || !appObj) return NO;
    if (MB(up, "busy")) {
        showToast(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe6\x9b\xb4\xe6\x96\xb0\xe2\x80\xa6")); // 正在后台更新…
        return YES;
    }
    id arrCls = CLS("NSArray");
    if (!arrCls || !responds(arrCls, "arrayWithObject:")) return NO;
    id arr = M1(arrCls, "arrayWithObject:", appObj);
    if (!arr) return NO;
    if (gSilentName) MV(gSilentName, "release");
    gSilentName = retain(name ? name : nsstr(""));
    gSilentStart = nowSeconds();
    gSilentSawBusy = NO;
    ((void (*)(id, SEL, id, BOOL))objc_msgSend)(
        up, S("start:automatic:"), arr, NO);
    id msg = M1(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe6\x9b\xb4\xe6\x96\xb0\xef\xbc\x9a"), // 正在后台更新：
                "stringByAppendingString:", gSilentName);
    showToast(M1(msg, "stringByAppendingString:", nsstr("\xe2\x80\xa6"))); // …
    id tcls = CLS("NSTimer");
    if (tcls && gHelper && responds(tcls, "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:")) {
        if (gSilentTimer) { MV(gSilentTimer, "invalidate"); MV(gSilentTimer, "release"); }
        gSilentTimer = retain(((id (*)(id, SEL, double, id, SEL, id, BOOL))objc_msgSend)(
            tcls, S("scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"),
            2.0, gHelper, S("silentPoll:"), NULL, YES));
    }
    return YES;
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
static id gPendingRecord = NULL, gPendingCandidates = NULL;
static BOOL gAwaitingInstallChoice = NO; // IPA downloaded, panel shown
static void helperUpdateChoice(id self, SEL cmd, id sender);
static void showInstallChoiceAfterDownload(void);
static NSInteger gSelfLastPct = -1;
static double gSelfStart = 0;
static id gSelfPollTimer = NULL;
static id gDirectTarget = NULL, gDirectSelector = NULL, gDirectClassName = NULL;
static BOOL gHostEnumerated = NO; // full class scan done once, cached
static BOOL gSelfInstallTriggered = NO; // host installer already invoked
static NSInteger gDirectArgKind = 0; // 1 = NSURL, 2 = path NSString
static BOOL gHostExtract = NO, gHostAppInfo = NO, gHostSign = NO;
static BOOL gHostNotifyEvidence = NO;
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
static id firstCandidateString(void) {
    if (!gSelfCandidates || MCount(gSelfCandidates) == 0)
        return nsstr("-");
    id s = asString(MAt(gSelfCandidates, 0));
    return (s && strLen(s) > 0) ? s : nsstr("-");
}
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
static id tempDirPath(void) {
    id fm = fmgr();
    id u = fm ? M(fm, "temporaryDirectory") : NULL;
    id p = u ? asString(M(u, "path")) : NULL;
    if (p) return p;
    p = cachesPath();
    return p ? p : prefsDir();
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
    if (gSelfSession) {
        MV(gSelfSession, "finishTasksAndInvalidate");
        MV(gSelfSession, "release"); gSelfSession = NULL;
    }
    if (gSelfTask) { MV(gSelfTask, "release"); gSelfTask = NULL; }
    if (gSelfCandidates) {
        MV(gSelfCandidates, "release"); gSelfCandidates = NULL;
    }
    gSelfCandidateIndex = 0;
    gSelfResumeOffset = 0; gSelfExpectedBytes = -1;
    if (gSelfResumeData) { MV(gSelfResumeData, "release"); gSelfResumeData = NULL; }
    if (!keepIPA && gSelfWorkDir) removePath(gSelfWorkDir);
    gAwaitingInstallChoice = NO;
    gSelfBusy = NO;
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
static void selfSucceed(void) {
    id name = gSelfName ? gSelfName : nsstr("");
    selfCleanup(NO);
    silentFinish(appendStr(
        nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x9a"), name));
    // 更新完成：
}
static void helperSelfPoll(id self, SEL cmd, id timer);
static void startSelfPoll(void) {
    id tcls = CLS("NSTimer");
    if (!tcls || !gHelper ||
        !responds(tcls, "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"))
        return;
    if (gSelfPollTimer) {
        MV(gSelfPollTimer, "invalidate"); MV(gSelfPollTimer, "release");
    }
    gSelfPollTimer = retain(((id (*)(id, SEL, double, id, SEL, id, BOOL))objc_msgSend)(
        tcls, S("scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"),
        2.0, gHelper, S("selfPoll:"), NULL, YES));
}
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
static BOOL triggerHostInstallNow(void) {
    gSelfStage = 2; gSelfStart = nowSeconds();
    id fileURL = M1(CLS("NSURL"), "fileURLWithPath:", gSelfDestPath);
    if (gDirectTarget && gDirectSelector) {
        id arg = gDirectArgKind == 2 ? gSelfDestPath : fileURL;
        if (arg && responds(gDirectTarget, utf8Of(gDirectSelector))) {
            ((id (*)(id, SEL, id))objc_msgSend)(gDirectTarget,
                S(utf8Of(gDirectSelector)), arg);
            gSelfInstallTriggered = YES;
            showToast(appendStr(
                nsstr("\xe5\xb7\xb2\xe4\xba\xa4\xe7\xbb\x99\xe5\xae\xbf\xe4\xb8\xbb\xe5\xae\x89\xe8\xa3\x85\xef\xbc\x9a"),
                gSelfName)); // 已交给宿主安装：
            selfCleanup(YES); // keep IPA file for host; no poll wait
            return YES;
        }
    }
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
// Fallback only (host extract/LCAppInfo missing or self install
// failed): hand the IPA to the host installer WITHOUT switching
// tabs. The user chooses replace-vs-new on the source page
// itself (startSelfUpdate panel); never jump to the App page.
static BOOL tryDirectOrNotifyInstall(void) {
    return triggerHostInstallNow();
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
static void selfSignDoneMain(void *ctx);
static void signCompletionInvoke(void *block, BOOL success, id error) {
    (void)block;
    id job = newDict();
    id numCls = CLS("NSNumber");
    if (numCls && responds(numCls, "numberWithBool:"))
        dictSet(job, "success", ((id (*)(id, SEL, BOOL))objc_msgSend)(
            numCls, S("numberWithBool:"), success));
    id errStr = asString(error);
    if (!errStr && error) errStr = asString(M(error, "localizedDescription"));
    if (errStr) dictSet(job, "error", errStr);
    dispatch_async_f(&_dispatch_main_q, retain(job), selfSignDoneMain);
}
static void signProgressInvoke(void *block, id progress) {
    (void)block; (void)progress; // toast already shows installing
}
static LCBlock gSignBlock, gProgressBlock;
static void rollbackSelfInstall(void) {
    // Remove the new bundle, put the old one back.
    if (gSelfTargetPath && fileExists(gSelfTargetPath))
        removePath(gSelfTargetPath);
    if (gSelfBackupPath && gSelfTargetPath &&
        fileExists(gSelfBackupPath))
        movePath(gSelfBackupPath, gSelfTargetPath);
}
static void selfSignDoneMain(void *ctx) {
    id job = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    BOOL success = MB(dictGet(job, "success"), "boolValue");
    id error = dictGet(job, "error");
    if (success) {
        if (gSelfBackupPath) removePath(gSelfBackupPath);
        selfSucceed();
    } else if (error && (containsCI(utf8Of(error) ? utf8Of(error) : "", "encrypted") ||
                          containsCI(utf8Of(error) ? utf8Of(error) : "", "Info.plist not found"))) {
        rollbackSelfInstall();
        id msg = nsstr("\xe7\xad\xbe\xe5\x90\x8d\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x8c\xe5\xb7\xb2\xe5\x9b\x9e\xe6\xbb\x9a\xe5\x88\xb0\xe6\x97\xa7\xe7\x89\x88\xe6\x9c\xac\xe3\x80\x82");
        // 签名失败，已回滚到旧版本。
        if (error && strLen(error) > 0)
            msg = appendStr(appendStr(msg, nsstr("\n")), error);
        selfFail(msg);
    } else {
        // Upstream LC leaves the app installed even if signing
        // failed (shows the sign error, keeps the bundle); match
        // it instead of rolling the whole update back.
        if (gSelfBackupPath) removePath(gSelfBackupPath);
        id name = gSelfName ? gSelfName : nsstr("");
        selfCleanup(NO);
        id toast = appendStr(nsstr("\xe6\x9b\xb4\xe6\x96\xb0\xe5\xae\x8c\xe6\x88\x90\xef\xbc\x88\xe7\xad\xbe\xe5\x90\x8d\xe8\xad\xe6\xe5\x91\x8a\xef\xbc\x89\xef\xbc\x9a"), name);
        // 更新完成（签名警告）：
        if (error && strLen(error) > 0)
            toast = appendStr(appendStr(toast, nsstr(" ")), error);
        silentFinish(toast);
    }
    if (job) MV(job, "release");
    if (pool) MV(pool, "release");
}
static void selfInstallFallbackMain(void *ctx) {
    id reason = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    if (reason && !gSelfPrimaryReason) gSelfPrimaryReason = retain(reason);
    if (!tryDirectOrNotifyInstall())
        selfFail(reason ? reason : nsstr(
            "\xe6\x89\xbe\xe4\xb8\x8d\xe5\x88\xb0\xe5\xae\xbf\xe4\xb8\xbb\xe5\xae\x89\xe8\xa3\x85\xe6\x8e\xa5\xe5\x8f\xa3\xe3\x80\x82"));
            // 找不到宿主安装接口。
    if (reason) MV(reason, "release");
    if (pool) MV(pool, "release");
}
static void selfInstallFatalMain(void *ctx) {
    id reason = (id)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    selfFail(reason);
    if (reason) MV(reason, "release");
    if (pool) MV(pool, "release");
}
static void selfInstallWork(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    typedef int (*ExtractFn)(id, id, id);
    ExtractFn extractFn = (ExtractFn)dlsym((void *)-2, "extract");
    id unpackDir = pathJoin(gSelfWorkDir, "Unpack");
    makeDir(unpackDir);
    id progressCls = CLS("NSProgress");
    id progress = (progressCls &&
                   responds(progressCls, "discreteProgressWithTotalUnitCount:"))
        ? ((id (*)(id, SEL, long long))objc_msgSend)(progressCls,
            S("discreteProgressWithTotalUnitCount:"), 100) : NULL;
    int rc = extractFn ? extractFn(gSelfDestPath, unpackDir, progress) : -1;
    id payload = pathJoin(unpackDir, "Payload");
    id entries = dirEntries(payload);
    id appName = NULL;
    for (NSUInteger i = 0; i < MCount(entries); i++) {
        id e = MAt(entries, i);
        if (hasSuffix(e, ".app")) { appName = e; break; }
    }
    if (rc != 0 || !appName) {
        id emsg = nsstr("\xe8\xa7\xa3\xe5\x8c\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe5\xae\xbf\xe4\xb8\xbb" " extract" "\x20\xe8\xbf\x94\xe5\x9b\x9e\x20");
        // 解包失败：宿主 extract 返回
        emsg = appendStr(emsg, llString(rc));
        emsg = appendStr(emsg, nsstr("\xef\xbc\x8cIPA\x20")); // ，IPA
        emsg = appendStr(emsg, llString(fileSizeOf(gSelfDestPath)));
        emsg = appendStr(emsg, nsstr("\x20\xe5\xad\x97\xe8\x8a\x82\xef\xbc\x8cPayload\x20")); // 字节，Payload
        emsg = appendStr(emsg, llString((long long)MCount(entries)));
        emsg = appendStr(emsg, nsstr("\x20\xe9\xa1\xb9\xe3\x80\x82")); // 项。
        dispatch_async_f(&_dispatch_main_q, retain(emsg),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    id staged = M1(payload, "stringByAppendingPathComponent:", appName);
    // Never follow a symlinked bundle into the move/sign below.
    id fm = fmgr();
    id attrs = (fm && responds(fm, "attributesOfItemAtPath:error:"))
        ? ((id (*)(id, SEL, id, id *))objc_msgSend)(fm,
            S("attributesOfItemAtPath:error:"), staged, NULL) : NULL;
    if (strEq(asString(dictGet(attrs, "NSFileType")), "NSFileTypeSymbolicLink")) {
        dispatch_async_f(&_dispatch_main_q, retain(nsstr(
            "\xe8\xa7\xa3\xe5\x8c\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9aPayload\x20\xe5\x86\x85\xe6\x98\xaf\xe7\xac\xa6\xe5\x8f\xb7\xe9\x93\xbe\xe6\x8e\xa5\xe3\x80\x82")),
            selfInstallFatalMain);
        if (pool) MV(pool, "release");
        return;
    }
    id info = plistDictAt(pathJoin(staged, "Info.plist"));
    id newBundle = asString(dictGet(info, "CFBundleIdentifier"));
    id execName = asString(dictGet(info, "CFBundleExecutable"));
    BOOL execOK = execName && strLen(execName) > 0 &&
        !strEq(execName, ".") && !strEq(execName, "..") &&
        !(responds(execName, "containsString:") &&
          ((BOOL (*)(id, SEL, id))objc_msgSend)(execName,
              S("containsString:"), nsstr("/")));
    if (!info || !newBundle || !execOK) {
        dispatch_async_f(&_dispatch_main_q, retain(nsstr(
            "\xe8\xa7\xa3\xe5\x8c\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9aIPA\x20\xe5\x86\x85\x20Info.plist\x20\xe6\x97\xa0\xe6\xb3\x95\xe8\xaf\xbb\xe5\x8f\x96\xe3\x80\x82")),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    if (gSelfBundle && strLen(gSelfBundle) > 0 &&
        !idMatches(newBundle, gSelfBundle, NULL)) {
        id msg = appendStr(nsstr(
            "\xe5\x8c\x85\xe5\x90\x8d\xe4\xb8\x8d\xe4\xb8\x80\xe8\x87\xb4\xef\xbc\x8c\xe5\xb7\xb2\xe5\x8f\x96\xe6\xb6\x88\xe5\xae\x89\xe8\xa3\x85\xef\xbc\x9a"),
            newBundle); // 包名不一致，已取消安装：
        dispatch_async_f(&_dispatch_main_q, retain(msg), selfInstallFatalMain);
        if (pool) MV(pool, "release");
        return;
    }
    // Target, upstream LC semantics:
    //  mode 1 install-as-new: <bundle>_<timestamp>.app, old app
    //    untouched, no old config/data carried over.
    //  mode 0 replace: existing bundle in place, old config /
    //    dataUUID / containerInfo preserved (merged below).
    // Replace only on a bundle-ID match, never name-only, so a
    // same-named different app is never overwritten.
    id oldInfo = NULL, oldVer = NULL;
    id target = (gSelfInstallMode == 1)
        ? NULL : findExistingApp(gSelfBundle, gSelfName, &oldInfo, &oldVer);
    if (target) {
        id tInfo = plistDictAt(pathJoin(target, "Info.plist"));
        id tLC = plistDictAt(pathJoin(target, "LCAppInfo.plist"));
        BOOL idOK = idMatches(asString(dictGet(tLC, "LCOrignalBundleIdentifier")), gSelfBundle, NULL) ||
                    idMatches(asString(dictGet(tLC, "LCOriginalBundleIdentifier")), gSelfBundle, NULL) ||
                    idMatches(asString(dictGet(tLC, "LCBundleIdentifier")), gSelfBundle, NULL) ||
                    idMatches(asString(dictGet(tInfo, "CFBundleIdentifier")), gSelfBundle, NULL);
        if (!idOK) { target = NULL; oldInfo = NULL; }
    }
    if (!target) {
        id appsDir = pathJoin(documentsPath(), "Applications");
        makeDir(appsDir);
        id folder = sanitizeStem(newBundle);
        if (gSelfInstallMode == 1) {
            folder = appendStr(folder, nsstr("_"));
            folder = appendStr(folder, llString((long long)nowSeconds()));
        }
        folder = appendStr(folder, nsstr(".app"));
        target = M1(appsDir, "stringByAppendingPathComponent:", folder);
        if (fileExists(target)) { // taken by another app: unique folder
            folder = appendStr(appendStr(sanitizeStem(newBundle), nsstr("_")),
                               llString((long long)nowSeconds()));
            folder = appendStr(folder, nsstr(".app"));
            target = M1(appsDir, "stringByAppendingPathComponent:", folder);
        }
    }
    if (gSelfTargetPath) MV(gSelfTargetPath, "release");
    gSelfTargetPath = retain(target);
    id backup = appendStr(target, nsstr(".lcsg-backup-"));
    backup = appendStr(backup, llString((long long)nowSeconds()));
    if (gSelfBackupPath) MV(gSelfBackupPath, "release");
    gSelfBackupPath = retain(backup);
    BOOL hadOld = fileExists(target);
    id moveErr = NULL;
    if (hadOld && !movePathErr(target, backup, &moveErr)) {
        id mmsg = nsstr("\xe5\xae\x89\xe8\xa3\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe6\x97\xa7\xe7\x89\x88\xe6\x9c\xac\xe6\x97\xa0\xe6\xb3\x95\xe7\xa7\xbb\xe5\x8a\xa8\xef\xbc\x88\xe5\x8f\xaf\xe8\x83\xbd\xe6\xad\xa3\xe5\x9c\xa8\xe8\xbf\x90\xe8\xa1\x8c\xef\xbc\x89\xe3\x80\x82");
        // 安装失败：旧版本无法移动（可能正在运行）。
        if (moveErr) mmsg = appendStr(appendStr(mmsg, nsstr("\n")), moveErr);
        dispatch_async_f(&_dispatch_main_q, retain(mmsg),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    moveErr = NULL;
    if (!movePathErr(staged, target, &moveErr)) {
        if (hadOld) movePath(backup, target);
        id mmsg = nsstr("\xe5\xae\x89\xe8\xa3\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe6\x96\xb0\xe7\x89\x88\xe6\x9c\xac\xe6\x97\xa0\xe6\xb3\x95\xe7\xae\x89\xe5\x85\xa5" " Applications\xe3\x80\x82");
        // 安装失败：新版本无法移入 Applications。
        if (moveErr) mmsg = appendStr(appendStr(mmsg, nsstr("\n")), moveErr);
        dispatch_async_f(&_dispatch_main_q, retain(mmsg),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    // Preserve old settings/dataUUID/containers; reset patch
    // revision so the NEW executable gets patched + signed.
    id merged = newDict();
    if (oldInfo && gSelfInstallMode == 0) {
        id keys = M(oldInfo, "allKeys");
        for (NSUInteger i = 0; i < MCount(keys); i++) {
            id k = MAt(keys, i);
            if (strEq(k, "LCPatchRevision") || strEq(k, "LCExpirationDate") ||
                strEq(k, "LCTeamId"))
                continue;
            id v = M1(oldInfo, "objectForKey:", k);
            if (v && k) ((void (*)(id, SEL, id, id))objc_msgSend)(merged,
                S("setObject:forKey:"), v, k);
        }
    }
    if (responds(merged, "writeToFile:atomically:"))
        ((BOOL (*)(id, SEL, id, BOOL))objc_msgSend)(merged,
            S("writeToFile:atomically:"),
            pathJoin(target, "LCAppInfo.plist"), YES);
    id appInfoCls = CLS("LCAppInfo");
    id appInfo = NULL;
    if (appInfoCls && clsHasInstMethod(appInfoCls, "initWithBundlePath:"))
        appInfo = ((id (*)(id, SEL, id))objc_msgSend)(
            M(appInfoCls, "alloc"), S("initWithBundlePath:"), target);
    if (!appInfo) {
        rollbackSelfInstall();
        dispatch_async_f(&_dispatch_main_q, retain(nsstr(
            "\xe5\xae\x89\xe8\xa3\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9aLCAppInfo\x20\xe6\x97\xa0\xe6\xb3\x95\xe5\x88\x9d\xe5\xa7\x8b\xe5\x8c\x96\xef\xbc\x8c\xe5\xb7\xb2\xe5\x9b\x9e\xe6\xbb\x9a\xe3\x80\x82")),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    if (responds(appInfo, "setRelativeBundlePath:"))
        MV1(appInfo, "setRelativeBundlePath:", M(target, "lastPathComponent"));
    if (responds(appInfo, "setInstallationDate:"))
        MV1(appInfo, "setInstallationDate:", M(CLS("NSDate"), "date"));
    if ((gSelfInstallMode == 1 || !hadOld) && responds(appInfo, "setSpoofSDKVersion:"))
        MVB(appInfo, "setSpoofSDKVersion:", YES);
    if (responds(appInfo, "save")) MV(appInfo, "save");
    id completion = makeGlobalBlock((void *)signCompletionInvoke, &gSignBlock);
    id progBlock = makeGlobalBlock((void *)signProgressInvoke, &gProgressBlock);
    if (!completion) {
        rollbackSelfInstall();
        dispatch_async_f(&_dispatch_main_q, retain(nsstr(
            "\xe5\xae\x89\xe8\xa3\x85\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe6\x97\xa0\xe6\xb3\x95\xe5\x88\x9b\xe5\xbb\xba\xe7\xad\xbe\xe5\x90\x8d\xe5\x9b\x9e\xe8\xb0\x83\xef\xbc\x8c\xe5\xb7\xb2\xe5\x9b\x9e\xe6\xbb\x9a\xe3\x80\x82")),
            selfInstallFallbackMain);
        if (pool) MV(pool, "release");
        return;
    }
    // Keep appInfo alive until the async signing completes; the
    // completion path releases it via the poll timer cleanup is
    // not guaranteed, so leak one small object per update rather
    // than risk use-after-free inside the host signer.
    retain(appInfo);
    ((void (*)(id, SEL, id, id, BOOL))objc_msgSend)(appInfo,
        S("patchExecAndSignIfNeedWithCompletionHandler:progressHandler:forceSign:"),
        completion, progBlock, NO);
    if (pool) MV(pool, "release");
}
static void beginSelfInstall(void) {
    // Download finished first, then the choice was made on the
    // CURRENT (source) page: gSelfInstallMode 0 = replace
    // keeping data, 1 = install as
    // new. Install right here via the host's own extract() +
    // LCAppInfo patch/sign (selfInstallWork honors the mode,
    // preserves dataUUID/config on replace, rolls back on
    // failure) -- no tab switch, no host choice pending on the
    // App page. Only if those host interfaces are missing fall
    // back to the host installer entry, still without switching.
    if (gHostExtract && gHostAppInfo) {
        gSelfStage = 1;
        gSelfInstallTriggered = YES; // didComplete must not re-run
        gSelfStart = nowSeconds();
        showToast(appendStr(
            nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe5\xae\x89\xe8\xa3\x85\xef\xbc\x9a"),
            gSelfName)); // 正在后台安装：
        startSelfPoll(); // signing timeout guard (stage 1)
        void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
        dispatch_queue_t q = fn
            ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0)
            : NULL;
        if (q) dispatch_async_f(q, NULL, selfInstallWork);
        else selfInstallWork(NULL);
        return;
    }
    if (!tryDirectOrNotifyInstall())
        selfFail(nsstr("\xe6\x89\xbe\xe4\xb8\x8d\xe5\x88\xb0\xe5\xae\xbf\xe4\xbb\xbb\xe5\xae\x89\xe8\xa3\x85\xe7\xa8\x8b\xe5\xba\x8f\xe3\x80\x82"));
        // 找不到宿主安装程序。
}
static void validateAndBeginInstall(void);
// NSURLSession download delegate (helper class methods).
static void helperDlWrite(id self, SEL cmd, id session, id task,
                          long long written, long long totalWritten,
                          long long totalExpected) {
    (void)self; (void)cmd; (void)session; (void)task; (void)written;
    if (!gSelfBusy || totalExpected <= 0) return;
    // totalExpected is this response's length; with a Range resume
    // the full size is offset + response length.
    gSelfExpectedBytes = gSelfResumeOffset + totalExpected;
    long long doneBytes = gSelfResumeOffset + totalWritten;
    NSInteger pct = (NSInteger)(doneBytes * 100 / gSelfExpectedBytes);
    if (pct == gSelfLastPct) return;
    gSelfLastPct = pct;
    id msg = appendStr(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe4\xb8\x8b\xe8\xbd\xbd\xef\xbc\x9a"),
                       gSelfName); // 正在下载：
    msg = appendStr(msg, nsstr(" "));
    msg = appendStr(msg, llString(pct));
    msg = appendStr(msg, nsstr("%"));
    showToast(msg);
}
static void helperDlFinish(id self, SEL cmd, id session, id task, id location) {
    (void)self; (void)cmd; (void)session;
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
    if (status == 206 && gSelfResumeOffset > 0 &&
        fileSizeOf(gSelfDestPath) == gSelfResumeOffset) {
        // Range resume accepted: append the remainder to the
        // partial file instead of replacing it.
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
    }
    id cfgCls = CLS("NSURLSessionConfiguration");
    id cfg = cfgCls ? M(cfgCls, "defaultSessionConfiguration") : NULL;
    id sesCls = CLS("NSURLSession");
    id queue = M(CLS("NSOperationQueue"), "mainQueue");
    id session = (sesCls && cfg && gHelper &&
                  responds(sesCls, "sessionWithConfiguration:delegate:delegateQueue:"))
        ? ((id (*)(id, SEL, id, id, id))objc_msgSend)(sesCls,
            S("sessionWithConfiguration:delegate:delegateQueue:"),
            cfg, gHelper, queue) : NULL;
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
            S("requestWithURL:cachePolicy:timeoutInterval:"), dlURL, 0, 600.0)
        : NULL;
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
    if (!task && session && req && responds(session, "downloadTaskWithRequest:"))
        task = M1(session, "downloadTaskWithRequest:", req);
    if (!task) return NO;
    if (gSelfSession && gSelfSession != session) {
        MV(gSelfSession, "finishTasksAndInvalidate");
        MV(gSelfSession, "release");
    }
    if (gSelfTask && gSelfTask != task) MV(gSelfTask, "release");
    gSelfInstallTriggered = NO;
    gSelfSession = retain(session);
    gSelfTask = retain(task);
    id msg = appendStr(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe4\xb8\x8b\xe8\xbd\xbd\xef\xbc\x9a"),
                       gSelfName); // 正在下载：
    if (gSelfRetryCount > 0) {
        msg = appendStr(msg, nsstr(" ("));
        msg = appendStr(msg, nsstr("\xe9\x87\x8d\xe8\xaf\x95 ")); // 重试
        msg = appendStr(msg, llString(gSelfRetryCount));
        msg = appendStr(msg, nsstr("/3)"));
    }
    showToast(msg);
    MV(task, "resume");
    return YES;
}
// Interrupted download (network drop mid-IPA, expired signed
// redirect, ...): retry the SAME source-original link, up to
// 2 retries. Never guess variant links -- their 404s used to
// mask the real interruption in the failure alert.
static BOOL tryRetrySameDownload(void) {
    if (!gSelfBusy || gSelfStage != 0 || !gSelfCandidates) return NO;
    if (gSelfRetryCount >= 3) return NO;
    gSelfRetryCount++;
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
    // show the install choice on the current page (or install
    // directly when no same-bundle app exists).
    showInstallChoiceAfterDownload();
}
static void helperDlComplete(id self, SEL cmd, id session, id task, id error) {
    (void)self; (void)cmd;
    if (gSelfInstallTriggered) {
        // Host installer was already invoked in didFinish; this
        // completion callback has nothing left to do.
        if (session && session != gSelfSession)
            MV(session, "finishTasksAndInvalidate");
        return;
    }
    if (task && gSelfTask && task != gSelfTask) {
        // Validation in didFinish already started a retry; do not
        // tear down the new attempt's session/task.
        if (session && session != gSelfSession)
            MV(session, "finishTasksAndInvalidate");
        return;
    }
    if (gSelfSession) {
        MV(gSelfSession, "finishTasksAndInvalidate");
        MV(gSelfSession, "release"); gSelfSession = NULL;
    }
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
        if (tryRetrySameDownload()) return;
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
static BOOL startSelfUpdateMode(id record, id candidateURLs, NSInteger mode) {
    if (gSelfBusy) {
        showToast(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe6\x9b\xb4\xe6\x96\xb0\xe2\x80\xa6"));
        return YES;
    }
    if (!candidateURLs || MCount(candidateURLs) == 0) return NO;
    enumerateHostInstallers();
    if (gSelfName) MV(gSelfName, "release");
    if (gSelfBundle) MV(gSelfBundle, "release");
    if (gSelfVersion) MV(gSelfVersion, "release");
    if (gSelfError) { MV(gSelfError, "release"); gSelfError = NULL; }
    if (gSelfTargetPath) { MV(gSelfTargetPath, "release"); gSelfTargetPath = NULL; }
    if (gSelfBackupPath) { MV(gSelfBackupPath, "release"); gSelfBackupPath = NULL; }
    gSelfName = retain(dictGet(record, "name") ? dictGet(record, "name") : nsstr(""));
    gSelfBundle = retain(dictGet(record, "bundle") ? dictGet(record, "bundle") : nsstr(""));
    gSelfVersion = retain(dictGet(record, "version") ? dictGet(record, "version") : nsstr(""));
    id initVer = NULL;
    findExistingApp(gSelfBundle, gSelfName, NULL, &initVer);
    if (gSelfInitialVersion) MV(gSelfInitialVersion, "release");
    gSelfInitialVersion = retain(initVer);
    id work = pathJoin(tempDirPath(), "LCSourcesGridUpdate-");
    work = appendStr(work, llString((long long)nowSeconds()));
    work = appendStr(work, nsstr("-"));
    work = appendStr(work, sanitizeStem(gSelfBundle));
    if (gSelfWorkDir) MV(gSelfWorkDir, "release");
    gSelfWorkDir = retain(work);
    if (!makeDir(gSelfWorkDir)) {
        selfFail(nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9a\xe4\xb8\xb4\xe6\x97\xb6\xe7\x9b\xae\xe5\xbd\x95\xe6\x97\xa0\xe6\xb3\x95\xe5\x88\x9b\xe5\xbb\xba\xe3\x80\x82"));
        return YES;
    }
    if (gSelfDestPath) MV(gSelfDestPath, "release");
    gSelfDestPath = retain(pathJoin(gSelfWorkDir, "App.ipa"));
    if (gSelfCandidates) MV(gSelfCandidates, "release");
    gSelfCandidates = retain(candidateURLs);
    gSelfCandidateIndex = 0;
    gSelfRetryCount = 0;
    gSelfInstallMode = mode;
    gAwaitingInstallChoice = NO;
    gSelfHTTPStatus = 0; gSelfRedirectTried = NO;
    gSelfInstallTriggered = NO;
    if (gSelfRedirectURL) { MV(gSelfRedirectURL, "release"); gSelfRedirectURL = NULL; }
    if (gSelfPrimaryReason) { MV(gSelfPrimaryReason, "release"); gSelfPrimaryReason = NULL; }
    gSelfBusy = YES;
    if (!startSelfDownloadAttempt()) {
        // Skip unusable candidates, then fail with diagnostics.
        if (tryNextDownloadCandidate()) return YES;
        gSelfBusy = NO;
        selfFail(nsstr("\xe4\xb8\x8b\xe8\xbd\xbd\xe5\xa4\xb1\xe8\xb4\xa5\xef\xbc\x9aNSURLSession\x20\xe4\xb8\x8d\xe5\x8f\xaf\xe7\x94\xa8\xe3\x80\x82"));
        return YES;
    }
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
    if (gSelfBusy) {
        showToast(nsstr("\xe6\xad\xa3\xe5\x9c\xa8\xe5\x90\x8e\xe5\x8f\xb0\xe6\x9b\xb4\xe6\x96\xb0\xe2\x80\xa6"));
        return YES;
    }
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
static void showInstallChoiceAfterDownload(void) {
    id existing = gSelfBundle
        ? findExistingApp(gSelfBundle, gSelfName, NULL, NULL) : NULL;
    BOOL idOK = NO;
    if (existing) {
        id tInfo = plistDictAt(pathJoin(existing, "Info.plist"));
        id tLC = plistDictAt(pathJoin(existing, "LCAppInfo.plist"));
        idOK = idMatches(asString(dictGet(tLC, "LCOrignalBundleIdentifier")), gSelfBundle, NULL) ||
               idMatches(asString(dictGet(tLC, "LCOriginalBundleIdentifier")), gSelfBundle, NULL) ||
               idMatches(asString(dictGet(tLC, "LCBundleIdentifier")), gSelfBundle, NULL) ||
               idMatches(asString(dictGet(tInfo, "CFBundleIdentifier")), gSelfBundle, NULL);
    }
    if (!existing || !idOK) {
        gSelfInstallMode = 0;
        beginSelfInstall();
        return;
    }
    gAwaitingInstallChoice = YES;
    // didComplete must not re-validate / re-enter while the
    // panel is up; the IPA is already on disk.
    gSelfInstallTriggered = YES;
    hideToast();
    id panel = makePanel(292);
    if (!panel) { // no panel host: default replace/keep-data
        gAwaitingInstallChoice = NO;
        gSelfInstallMode = 0;
        beginSelfInstall();
        return;
    }
    CGRect pb = MRect(panel, "bounds");
    fullText(makeLabel(panel, nsstr("\xe5\xae\x89\xe8\xa3\x85"),
              rectMake(16, 14, pb.size.width - 32, 34),
              19, YES, labelColor()), 1);
    fullText(makeLabel(panel,
              nsstr("\xe5\xb7\xb2\xe6\x9c\x89\xe7\x9b\xb8\xe5\x90\x8c\xe5\x8c\x85\xe5\x90\x8d\xe7\x9a\x84" "App\xe5\xad\x98\xe5\x9c\xa8\xe3\x80\x82\xe8\xaf\xb7\xe4\xbb\x8e\xe4\xb8\x8b\xe5\x88\x97" "App\xe4\xb8\xad\xe9\x80\x89\xe6\x8b\xa9\xe4\xb8\x80\xe4\xb8\xaa\xe6\x9b\xbf\xe6\x8d\xa2\xe6\x88\x96\xe5\xae\x89\xe8\xa3\x85\xe4\xb8\xba\xe6\x96\xb0" "App\xe3\x80\x82"),
              rectMake(16, 50, pb.size.width - 32, 52),
              14, NO, secondaryColor()), 3);
    CGFloat y = 112;
    panelButton(panel, nsstr("\xe5\xae\x89\xe8\xa3\x85\xe4\xb8\xba\xe6\x96\xb0" "App\xef\xbc\x88\xe5\x85\xa8\xe6\x96\xb0\xe5\xae\x89\xe8\xa3\x85\xef\xbc\x89"), y,
                "updateChoice:", 1), y += 54;
    id replaceTitle = appendStr(nsstr("\xe6\x9b\xbf\xe6\x8d\xa2 "), M(existing, "lastPathComponent"));
    replaceTitle = appendStr(replaceTitle, nsstr("\xef\xbc\x88\xe4\xbf\x9d\xe7\x95\x99\xe6\x95\xb0\xe6\x8d\xae\xe6\x9b\xb4\xe6\x96\xb0\xef\xbc\x89"));
    id rb = panelButton(panel, replaceTitle, y, "updateChoice:", 0);
    if (rb && responds(rb, "setTitleColor:forState:"))
        ((void (*)(id, SEL, id, NSUInteger))objc_msgSend)(
            rb, S("setTitleColor:forState:"),
            colorRGBA(1.0, 0.23, 0.19, 1.0), 0); // destructive, as upstream
    y += 54;
    panelButton(panel, nsstr("\xe7\xbb\x88\xe6\xad\xa2\xe5\xae\x89\xe8\xa3\x85"), y, "updateChoice:", 2);
}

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
static BOOL gFreshBusy = NO;
static id gFreshRecord = NULL;   // retained record dict
static id gFreshSrcAddr = NULL;  // retained source JSON address
static id gFreshURL = NULL;      // retained NSURL, source-original
static id gFreshVersion = NULL, gFreshBuild = NULL;
static id gFreshDownloadStr = NULL;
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
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    id record = gFreshRecord;
    id srcAddr = gFreshSrcAddr;
    id bundle = record ? dictGet(record, "bundle") : NULL;
    id foundURL = NULL, foundVer = NULL, foundBuild = NULL, foundDl = NULL;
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
            appVersionFields(a, &ver, &build, &download, &downloads);
            if (!download) continue;
            // Several entries for one bundleID: keep the newest.
            if (foundDl &&
                compareVersionBuild(ver, build, foundVer, foundBuild) <= 0)
                continue;
            foundVer = ver; foundBuild = build; foundDl = download;
        }
    }
    if (foundDl) foundURL = originalURLFromString(foundDl, srcAddr);
    if (gFreshURL) { MV(gFreshURL, "release"); gFreshURL = NULL; }
    if (gFreshVersion) { MV(gFreshVersion, "release"); gFreshVersion = NULL; }
    if (gFreshBuild) { MV(gFreshBuild, "release"); gFreshBuild = NULL; }
    if (gFreshDownloadStr) {
        MV(gFreshDownloadStr, "release"); gFreshDownloadStr = NULL;
    }
    gFreshURL = retain(foundURL);
    gFreshVersion = retain(foundVer);
    gFreshBuild = retain(foundBuild);
    gFreshDownloadStr = retain(foundDl);
    if (pool) MV(pool, "release");
    dispatch_async_f(&_dispatch_main_q, NULL, freshLinkDoneMain);
}
static void freshLinkDoneMain(void *ctx);
static void freshLinkDoneMain(void *ctx) {
    (void)ctx;
    id pool = M(CLS("NSAutoreleasePool"), "new");
    gFreshBusy = NO;
    id record = gFreshRecord;
    id url = gFreshURL;
    if (record && url) {
        // Refresh the record to what the source says right now.
        if (nonEmptyStr(gFreshVersion))
            dictSet(record, "version", gFreshVersion);
        if (nonEmptyStr(gFreshBuild))
            dictSet(record, "build", gFreshBuild);
        if (nonEmptyStr(gFreshDownloadStr)) {
            dictSet(record, "download", gFreshDownloadStr);
            id one = newArray();
            arrAdd(one, gFreshDownloadStr);
            dictSet(record, "downloads", one);
        }
    }
    if (!url && record) {
        // Source re-fetch failed / bundleID not found: fall back
        // to the single cached link, still exactly as published.
        url = originalURLFromString(dictGet(record, "download"),
                                     gFreshSrcAddr);
    }
    BOOL started = NO;
    if (record && url) {
        id candidates = newArray();
        arrAdd(candidates, url);
        started = startSelfUpdate(record, candidates);
    }
    if (!started) {
        hideToast();
        showInstallAlert(nsstr(
            "没有下载链接：重新拉取源后没找到这个软件的下载地址，请点左上角刷新后重试。"));
    }
    if (gFreshRecord) { MV(gFreshRecord, "release"); gFreshRecord = NULL; }
    if (gFreshSrcAddr) { MV(gFreshSrcAddr, "release"); gFreshSrcAddr = NULL; }
    if (gFreshURL) { MV(gFreshURL, "release"); gFreshURL = NULL; }
    if (gFreshVersion) { MV(gFreshVersion, "release"); gFreshVersion = NULL; }
    if (gFreshBuild) { MV(gFreshBuild, "release"); gFreshBuild = NULL; }
    if (gFreshDownloadStr) {
        MV(gFreshDownloadStr, "release"); gFreshDownloadStr = NULL;
    }
    if (pool) MV(pool, "release");
}
static void installAppAtIndex(NSInteger idx) {
    if (idx < 0 || idx >= (NSInteger)MCount(gApps)) return;
    if (gSelfBusy || gFreshBusy) {
        showToast(nsstr("正在后台更新…"));
        return;
    }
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
    gFreshBusy = YES;
    gFreshRecord = retain(a);
    gFreshSrcAddr = retain(srcAddr);
    showToast(nsstr("正在定位源链接…"));
    void *fn = dlsym((void *)-2, "dispatch_get_global_queue");
    dispatch_queue_t q = fn
        ? ((dispatch_queue_t (*)(long, unsigned long))fn)(0, 0) : NULL;
    if (q) dispatch_async_f(q, NULL, freshLinkWork);
    else freshLinkWork(NULL);
}
static void helperCardTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger idx = senderTag(sender);
    if (gMode == 0) {
        if (idx < 0 || idx >= (NSInteger)MCount(gSources)) return;
        id nm = dictGet(MAt(gSources, (NSUInteger)idx), "name");
        if (gSourceFilter) MV(gSourceFilter, "release");
        gSourceFilter = retain(nm);
        ensureAppsLoaded(nm);
        gMode = 1;
        gFilter = 0;
        refresh();
    } else if (gFilter == 1) {
        // Updates list: tap opens choice menu (update / ignore
        // this version / ignore forever / cancel), not direct install.
        showIgnoreMenu(idx);
    } else {
        showDetail(idx);
    }
}
static void helperCardLongPressed(id self, SEL cmd, id recognizer) {
    (void)self; (void)cmd;
    if (!recognizer || !responds(recognizer, "state")) return;
    NSInteger state = ((NSInteger (*)(id, SEL))objc_msgSend)(recognizer, S("state"));
    if (state != 1) return; // began only
    id view = M(recognizer, "view");
    NSInteger idx = senderTag(view);
    if (idx >= 0) showIgnoreMenu(idx);
}
static void helperBackTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (MCount(gApps) > 0) recomputeCounts();
    endSpinnerUI();
    gDataVersion++;
    gMode = 0;
    if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
    gFilter = 0;
    refresh();
}
static void helperUpdatesTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    ensureAppsLoaded(NULL); // in-memory catalogs only, no fetching
    gMode = 1;
    gFilter = 1;
    if (gSourceFilter) { MV(gSourceFilter, "release"); gSourceFilter = NULL; }
    refresh();
}
static void helperSettingsTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    showSettings();
}
static void helperPanelClose(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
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
}
static void helperSearchRebuild(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    if (gQuery && responds(gQuery, "length") &&
        ((NSUInteger (*)(id, SEL))objc_msgSend)(gQuery, S("length")) > 0) {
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
    if (field) MV(field, "resignFirstResponder");
    return YES;
}
static void helperColsTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    NSInteger cols = senderTag(sender);
    if (cols >= 1 && cols <= 4) gCols = cols;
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
static void helperWallSwitchChanged(id self, SEL cmd, id sender) {
    (void)self; (void)cmd;
    gWallOn = sender ? MB(sender, "isOn") : YES;
    gWallTried = NO;
    if (gWallImage) { MV(gWallImage, "release"); gWallImage = NULL; }
    saveLayout();
    gDataVersion++;
    refresh();
    showSettings();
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
static void helperNativeTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    if (gPanelView) MVB(gPanelView, "setHidden:", YES);
    gNativeMode = YES;
    refresh();
}
static void helperManageTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    callBrowser("manage");
}
static void helperAddTapped(id self, SEL cmd, id sender) {
    (void)self; (void)cmd; (void)sender;
    callBrowser("add");
}
static void endSpinnerUI(void) {
    gManualRefreshing = NO;
    gManualGen++; // invalidate pending timeout
    if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
        MV(gRefreshControl, "endRefreshing");
    id rc = gContentScroll ? M(gContentScroll, "refreshControl") : NULL;
    if (rc && responds(rc, "endRefreshing")) MV(rc, "endRefreshing");
}
static void finishManualRefresh(void) {
    gManualRefreshing = NO;
    if (gRefreshControl && responds(gRefreshControl, "endRefreshing"))
        MV(gRefreshControl, "endRefreshing");
    id rc = gContentScroll ? M(gContentScroll, "refreshControl") : NULL;
    if (rc && rc != gRefreshControl && responds(rc, "endRefreshing"))
        MV(rc, "endRefreshing");
    savePrefs(); // cache sources + count for next entry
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
    gIconFetchArmed = YES;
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
        // catalogs already in memory: parse now; fallback if still missing
        ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
            S("performSelector:withObject:afterDelay:"),
            S("parseAllApps:"), NULL, 0.3);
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
static void helperStoreChanged(id self, SEL cmd, id note) {
    (void)self; (void)cmd; (void)note;
    // Entering the page must not auto-load: only a manual refresh
    // reacts to store changes. Host/original-plugin loads are ignored.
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
            S("fallbackCheck:"), NULL, 2.0);
    }
    refresh();
}
static void helperParseAllApps(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    gCountParseScheduled = NO;
    if (!gManualRefreshing || gAppsLoadedAll) return;
    loadData(YES);
    ensureAppsLoaded(NULL);
    if (gAppsLoadedAll && !gLoading) { finishManualRefresh(); return; }
    if (!gFallbackScheduled && gHelper) {
        gFallbackScheduled = YES;
        if (responds(gHelper, "performSelector:withObject:afterDelay:"))
            ((void (*)(id, SEL, SEL, id, double))objc_msgSend)(gHelper,
                S("performSelector:withObject:afterDelay:"),
                S("fallbackCheck:"), NULL, 2.0);
        else gFallbackScheduled = NO;
    }
    refresh();
}
static void helperFallbackCheck(id self, SEL cmd, id arg) {
    (void)self; (void)cmd; (void)arg;
    gFallbackScheduled = NO;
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
    if (isKind(self, "UITabBarController") || isSelectedTabVC(self) ||
        classNameContains(self, "LCSVBrowser"))
        refresh();
}
static void hookViewWillAppear(id self, SEL cmd, BOOL animated) {
    if (origViewWillAppear)
        ((void (*)(id, SEL, BOOL))origViewWillAppear)(self, cmd, animated);
    if (classNameContains(self, "LCSVBrowser")) refresh();
}
static void hookSetSelectedIndex(id self, SEL cmd, NSUInteger idx) {
    if (origSetSelectedIndex)
        ((void (*)(id, SEL, NSUInteger))origSetSelectedIndex)(self, cmd, idx);
    refresh();
}
static void hookSetSelectedVC(id self, SEL cmd, id vc) {
    if (origSetSelectedVC)
        ((void (*)(id, SEL, id))origSetSelectedVC)(self, cmd, vc);
    refresh();
}
static void hookViewDidLayout(id self, SEL cmd) {
    if (origViewDidLayout)
        ((void (*)(id, SEL))origViewDidLayout)(self, cmd);
    if (!gOverlay || MB(gOverlay, "isHidden") || gRefreshing) return;
    if (!isSelectedTabVC(self) && !classNameContains(self, "LCSVBrowser")) return;
    CGRect b = MRect(M(self, "view"), "bounds");
    if (b.size.width > 0 && (b.size.width != gBuiltW || b.size.height != gBuiltH))
        refresh();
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
                class_addMethod(helperCls, S("backTapped:"), (IMP)helperBackTapped, "v@:@");
                class_addMethod(helperCls, S("updatesTapped:"), (IMP)helperUpdatesTapped, "v@:@");
                class_addMethod(helperCls, S("settingsTapped:"), (IMP)helperSettingsTapped, "v@:@");
                class_addMethod(helperCls, S("panelClose:"), (IMP)helperPanelClose, "v@:@");
                class_addMethod(helperCls, S("searchChanged:"), (IMP)helperSearchChanged, "v@:@");
                class_addMethod(helperCls, S("textFieldShouldReturn:"), (IMP)helperTextFieldReturn, "B@:@");
                class_addMethod(helperCls, S("colsTapped:"), (IMP)helperColsTapped, "v@:@");
                class_addMethod(helperCls, S("gridSwitchChanged:"), (IMP)helperGridSwitchChanged, "v@:@");
                class_addMethod(helperCls, S("wallSwitchChanged:"), (IMP)helperWallSwitchChanged, "v@:@");
                class_addMethod(helperCls, S("searchRebuild:"), (IMP)helperSearchRebuild, "v@:@");
                class_addMethod(helperCls, S("clearIgnored:"), (IMP)helperClearIgnored, "v@:@");
                class_addMethod(helperCls, S("nativeTapped:"), (IMP)helperNativeTapped, "v@:@");
                class_addMethod(helperCls, S("manageTapped:"), (IMP)helperManageTapped, "v@:@");
                class_addMethod(helperCls, S("addTapped:"), (IMP)helperAddTapped, "v@:@");
                class_addMethod(helperCls, S("reloadTapped:"), (IMP)helperReloadTapped, "v@:@");
                class_addMethod(helperCls, S("detailInstall:"), (IMP)helperDetailInstall, "v@:@");
                class_addMethod(helperCls, S("updateChoice:"), (IMP)helperUpdateChoice, "v@:@");
                class_addMethod(helperCls, S("detailIgnore:"), (IMP)helperDetailIgnore, "v@:@");
                class_addMethod(helperCls, S("detailIgnoreForever:"), (IMP)helperDetailIgnoreForever, "v@:@");
                class_addMethod(helperCls, S("detailUnignore:"), (IMP)helperDetailUnignore, "v@:@");
                class_addMethod(helperCls, S("detailNative:"), (IMP)helperDetailNative, "v@:@");
                class_addMethod(helperCls, S("storeChanged:"), (IMP)helperStoreChanged, "v@:@");
                class_addMethod(helperCls, S("parseAllApps:"), (IMP)helperParseAllApps, "v@:@");
                class_addMethod(helperCls, S("fallbackCheck:"), (IMP)helperFallbackCheck, "v@:@");
                class_addMethod(helperCls, S("manualTimeout:"), (IMP)helperManualTimeout, "v@:@");
                class_addMethod(helperCls, S("silentPoll:"), (IMP)helperSilentPoll, "v@:@");
                class_addMethod(helperCls, S("silentHideToast:"), (IMP)helperSilentHideToast, "v@:@");
                class_addMethod(helperCls, S("selfPoll:"), (IMP)helperSelfPoll, "v@:@");
                class_addMethod(helperCls, S("URLSession:downloadTask:didWriteData:totalBytesWritten:totalBytesExpectedToWrite:"), (IMP)helperDlWrite, "v@:@@qqq");
                class_addMethod(helperCls, S("URLSession:downloadTask:didFinishDownloadingToURL:"), (IMP)helperDlFinish, "v@:@@@");
                class_addMethod(helperCls, S("URLSession:task:didCompleteWithError:"), (IMP)helperDlComplete, "v@:@@@");
                objc_registerClassPair(helperCls);
            }
        }
        if (helperCls) gHelper = retain(M((id)helperCls, "new"));
    }
    installSwizzles();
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
    }
    refresh();
}
__attribute__((constructor)) static void lcSourcesGridInit(void) {
    // host check: only activate where Applications/ exists (LC host)
    id appsDir = pathJoin(documentsPath(), "Applications");
    if (!appsDir || !fileExists(appsDir)) return;
    dispatch_async_f(&_dispatch_main_q, NULL, installCallback);
}
