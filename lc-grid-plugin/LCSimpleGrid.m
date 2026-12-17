// LCSimpleGrid.m
// LiveContainer host-side plugin: simple icon grid over the Apps tab.
// Reads Documents/Applications/*.app, shows icon+name grid,
// tap launches via livecontainer://livecontainer-launch?bundle-name=...
// Long-press the grid toggle button (bottom-right) to switch grid/list.
// Only activates in the LiveContainer host process.

#import <UIKit/UIKit.h>
#import <objc/runtime.h>

static BOOL kGridEnabled = YES;
static const NSInteger kColumns = 4; // 改成 6 就是一行六个

@interface LCGridApp : NSObject
@property (nonatomic, copy) NSString *folderName;
@property (nonatomic, copy) NSString *displayName;
@property (nonatomic, strong) UIImage *icon;
@end
@implementation LCGridApp
@end

@interface LCGridOverlay : UIView <UICollectionViewDataSource, UICollectionViewDelegateFlowLayout>
@property (nonatomic, strong) UICollectionView *collectionView;
@property (nonatomic, strong) NSArray<LCGridApp *> *apps;
- (void)reloadApps;
@end

@implementation LCGridOverlay

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.backgroundColor = [UIColor systemBackgroundColor];
        UICollectionViewFlowLayout *layout = [[UICollectionViewFlowLayout alloc] init];
        layout.minimumInteritemSpacing = 16;
        layout.minimumLineSpacing = 20;
        layout.sectionInset = UIEdgeInsetsMake(16, 16, 16, 16);
        _collectionView = [[UICollectionView alloc] initWithFrame:self.bounds collectionViewLayout:layout];
        _collectionView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        _collectionView.backgroundColor = [UIColor clearColor];
        _collectionView.dataSource = self;
        _collectionView.delegate = self;
        [_collectionView registerClass:[UICollectionViewCell class] forCellWithReuseIdentifier:@"cell"];
        [self addSubview:_collectionView];
        [self reloadApps];
    }
    return self;
}

- (void)reloadApps {
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString *appsDir = [docs stringByAppendingPathComponent:@"Applications"];
    NSArray<NSString *> *entries = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:appsDir error:nil] ?: @[];
    NSMutableArray<LCGridApp *> *result = [NSMutableArray array];
    for (NSString *entry in entries) {
        if (![entry hasSuffix:@".app"]) continue;
        NSString *appPath = [appsDir stringByAppendingPathComponent:entry];
        NSDictionary *info = [NSDictionary dictionaryWithContentsOfFile:[appPath stringByAppendingPathComponent:@"Info.plist"]];
        if (!info) continue;
        LCGridApp *app = [[LCGridApp alloc] init];
        app.folderName = entry;
        app.displayName = info[@"CFBundleDisplayName"] ?: info[@"CFBundleName"] ?: [entry stringByDeletingPathExtension];
        // icon: largest AppIcon file in bundle
        NSString *bestIcon = nil;
        for (NSString *file in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:appPath error:nil]) {
            if ([file hasPrefix:@"AppIcon"] && [file hasSuffix:@".png"]) {
                if (!bestIcon || file.length > bestIcon.length) bestIcon = file;
            }
        }
        if (bestIcon) app.icon = [UIImage imageWithContentsOfFile:[appPath stringByAppendingPathComponent:bestIcon]];
        [result addObject:app];
    }
    [result sortUsingComparator:^NSComparisonResult(LCGridApp *a, LCGridApp *b) {
        return [a.displayName localizedStandardCompare:b.displayName];
    }];
    self.apps = result;
    [self.collectionView reloadData];
}

- (NSInteger)collectionView:(UICollectionView *)cv numberOfItemsInSection:(NSInteger)section {
    return self.apps.count;
}

- (UICollectionViewCell *)collectionView:(UICollectionView *)cv cellForItemAtIndexPath:(NSIndexPath *)indexPath {
    UICollectionViewCell *cell = [cv dequeueReusableCellWithReuseIdentifier:@"cell" forIndexPath:indexPath];
    for (UIView *v in cell.contentView.subviews) [v removeFromSuperview];
    LCGridApp *app = self.apps[indexPath.item];
    CGFloat w = cell.contentView.bounds.size.width;
    UIImageView *iconView = [[UIImageView alloc] initWithFrame:CGRectMake((w - 60) / 2, 0, 60, 60)];
    iconView.image = app.icon;
    iconView.contentMode = UIViewContentModeScaleAspectFit;
    iconView.layer.cornerRadius = 14;
    iconView.layer.cornerCurve = kCACornerCurveContinuous;
    iconView.clipsToBounds = YES;
    if (!app.icon) iconView.backgroundColor = [UIColor systemGray4Color];
    [cell.contentView addSubview:iconView];
    UILabel *label = [[UILabel alloc] initWithFrame:CGRectMake(0, 66, w, 32)];
    label.text = app.displayName;
    label.font = [UIFont systemFontOfSize:12];
    label.textAlignment = NSTextAlignmentCenter;
    label.numberOfLines = 2;
    [cell.contentView addSubview:label];
    return cell;
}

- (CGSize)collectionView:(UICollectionView *)cv layout:(UICollectionViewLayout *)layout sizeForItemAtIndexPath:(NSIndexPath *)indexPath {
    CGFloat total = cv.bounds.size.width - 32 - 16 * (kColumns - 1);
    return CGSizeMake(total / kColumns, 100);
}

- (void)collectionView:(UICollectionView *)cv didSelectItemAtIndexPath:(NSIndexPath *)indexPath {
    LCGridApp *app = self.apps[indexPath.item];
    NSString *encoded = [app.folderName stringByAddingPercentEncodingWithAllowedCharacters:[NSCharacterSet URLQueryAllowedCharacterSet]];
    NSURL *url = [NSURL URLWithString:[NSString stringWithFormat:@"livecontainer://livecontainer-launch?bundle-name=%@", encoded]];
    [[UIApplication sharedApplication] openURL:url options:@{} completionHandler:nil];
}

@end

static LCGridOverlay *gOverlay = nil;
static UIButton *gToggle = nil;

static UIViewController *LCGridTopVC(void) {
    UIWindow *window = nil;
    for (UIScene *scene in [UIApplication sharedApplication].connectedScenes) {
        if ([scene isKindOfClass:[UIWindowScene class]]) {
            for (UIWindow *w in ((UIWindowScene *)scene).windows) {
                if (w.isKeyWindow) window = w;
            }
        }
    }
    UIViewController *vc = window.rootViewController;
    while (vc.presentedViewController) vc = vc.presentedViewController;
    return vc;
}

static void LCGridRefresh(void) {
    UIViewController *vc = LCGridTopVC();
    if (!vc) return;
    // Only on the Apps tab: heuristic - navigation title contains Apps/应用
    NSString *title = vc.navigationItem.title ?: @"";
    BOOL onAppsTab = [title containsString:@"Apps"] || [title containsString:@"应用"];
    if (!kGridEnabled || !onAppsTab) {
        gOverlay.hidden = YES;
        return;
    }
    if (!gOverlay) {
        gOverlay = [[LCGridOverlay alloc] initWithFrame:vc.view.bounds];
        gOverlay.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    }
    if (gOverlay.superview != vc.view) {
        [gOverlay removeFromSuperview];
        [vc.view addSubview:gOverlay];
    }
    gOverlay.frame = vc.view.bounds;
    gOverlay.hidden = NO;
    [gOverlay reloadApps];
    if (!gToggle) {
        gToggle = [UIButton buttonWithType:UIButtonTypeSystem];
        [gToggle setTitle:@"网格/列表" forState:UIControlStateNormal];
        gToggle.backgroundColor = [UIColor secondarySystemBackgroundColor];
        gToggle.layer.cornerRadius = 16;
        [gToggle addTarget:[UIApplication sharedApplication] action:@selector(lcGridToggle) forControlEvents:UIControlEventTouchUpInside];
    }
    if (gToggle.superview != vc.view) {
        [gToggle removeFromSuperview];
        [vc.view addSubview:gToggle];
    }
    gToggle.frame = CGRectMake(vc.view.bounds.size.width - 116, vc.view.bounds.size.height - 120, 100, 36);
    [vc.view bringSubviewToFront:gToggle];
}

@implementation UIApplication (LCSimpleGrid)
- (void)lcGridToggle {
    kGridEnabled = !kGridEnabled;
    LCGridRefresh();
}
@end

__attribute__((constructor))
static void LCSimpleGridInit(void) {
    NSString *bundleID = [[NSBundle mainBundle] bundleIdentifier] ?: @"";
    // Host only: skip guest apps
    if (![bundleID containsString:@"livecontainer"] && ![bundleID containsString:@"livestore"]) return;
    dispatch_async(dispatch_get_main_queue(), ^{
        [NSTimer scheduledTimerWithTimeInterval:1.0 repeats:YES block:^(NSTimer *timer) {
            LCGridRefresh();
        }];
    });
}
