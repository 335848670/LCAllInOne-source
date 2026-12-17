#import "LCOrbitMultitask.h"
#import "LCOrbitHost.h"
#import "LCOrbitStorage.h"
#import <AVFoundation/AVFoundation.h>
#import <CoreFoundation/CoreFoundation.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <stdlib.h>
#import <string.h>
#import <UIKit/UIKit.h>

NSString *const LCOrbitMultitaskLaunchFailedNotification=@"LCOrbitMultitaskLaunchFailed";
NSString *const LCOrbitMultitaskMenuRequestedNotification=@"LCOrbitMultitaskMenuRequested";
NSString *const LCOrbitMultitaskConfigurationChangedNotification=@"LCOrbitMultitaskConfigurationChanged";
static NSString *const EnabledKey=@"LCFloatingMenu.fullscreenMultitask";
static NSString *const SystemMenuKey=@"LCFloatingMenu.systemMultitaskMenu";
// One atomic preference chooses the new mode; absent values retain legacy behavior.
static NSString *const SwitcherModeKey=@"LCFloatingMenu.taskSwitcherMode";
static NSString *const SwitcherPresentationKey=@"LCFloatingMenu.taskSwitcherPresentation";
static NSString *const PreviousModeKey=@"LCFloatingMenu.previousMultitaskMode";
static NSString *const AutoPiPKey=@"LCFloatingMenu.autoPiPApps";

@interface LCOrbitTaskWindow : NSObject
@property(nonatomic,weak) id window;
@property(nonatomic,copy) NSString *bundle, *container;
@property(nonatomic,copy) NSString *folder;
@property(nonatomic,copy) NSString *token;
@property(nonatomic) BOOL closing;
@property(nonatomic) NSTimeInterval lastActivated;
@end
@implementation LCOrbitTaskWindow @end

static NSMutableArray<LCOrbitTaskWindow *> *TaskWindows;
static __weak id ActiveWindow;
static NSUUID *PendingLaunch;
static NSDictionary *PendingGuest;

static id Call(id object,NSString *name) {
    SEL selector=NSSelectorFromString(name);
    return [object respondsToSelector:selector]?((id(*)(id,SEL))objc_msgSend)(object,selector):nil;
}
static NSUserDefaults *SharedDefaults(void) { return Call(NSUserDefaults.class,@"lcSharedDefaults"); }
static BOOL Fail(NSError **error,NSString *message) {
    if(error) *error=[NSError errorWithDomain:@"LCOrbitMultitask" code:1
        userInfo:@{NSLocalizedDescriptionKey:message}];
    return NO;
}
static Class NativeManager(void) {
    // Cache a found manager: the fallback below copies the whole
    // class list, and the card-page validation chain calls this
    // every second. Nil is never cached, so a late-registered
    // host class is still discovered.
    static Class cachedManager=nil;
    if(cachedManager)return cachedManager;
    Class manager=NSClassFromString(@"MultitaskWindowManager") ?: NSClassFromString(@"LiveContainerSwiftUI.MultitaskWindowManager");
    if(manager){cachedManager=manager;return manager;}
    // Swift's Objective-C runtime name may differ from the module-qualified
    // spelling. Locate the host bridge by its published selector instead.
    unsigned int count=0;
    Class *classes=objc_copyClassList(&count);
    for(unsigned int i=0;i<count;i++) {
        Class candidate=classes[i];
        const char *name=class_getName(candidate);
        if(name&&strstr(name,"MultitaskWindowManager")&&class_getClassMethod(candidate,NSSelectorFromString(@"orbitSupportsNativeTaskWindows"))) {
            manager=candidate;break;
        }
    }
    free(classes);
    if(manager)cachedManager=manager;
    return manager;
}
static void DismissTaskOverview(void) {
    Class switcher=NSClassFromString(@"LCOrbitTaskSwitcher");SEL dismiss=NSSelectorFromString(@"dismiss");
    if([switcher respondsToSelector:dismiss]) ((void(*)(id,SEL))objc_msgSend)(switcher,dismiss);
}
static void DismissTaskOverviewForActivating(id window) {
    Class switcher=NSClassFromString(@"LCOrbitTaskSwitcher");
    SEL dismiss=NSSelectorFromString(@"dismissForActivatingWindow:");
    if([switcher respondsToSelector:dismiss])
        ((void(*)(id,SEL,id))objc_msgSend)(switcher,dismiss,window);
    else DismissTaskOverview();
}
static void ScheduleClosingReset(id entryObject) {
    // closeWindow can fail to exit (guest hung / LC kept it): a
    // permanent closing flag hid the task from the deck and blocked
    // relaunch/close forever while its view could still cover host.
    __weak id weakEntry=entryObject;
    // Capture the token: entries are reused for another guest, and
    // a stale 5s timer must not clear the NEW close's flag.
    NSString *tokenAtSchedule=[entryObject respondsToSelector:@selector(token)]
        ? [entryObject token] : nil;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(5*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        id entry=weakEntry;
        if(!entry||![TaskWindows containsObject:entry])return;
        if(tokenAtSchedule && [entry respondsToSelector:@selector(token)] &&
           ![[entry token] isEqual:tokenAtSchedule])return;
        SEL closingSel=NSSelectorFromString(@"closing");
        SEL setClosingSel=NSSelectorFromString(@"setClosing:");
        if(![entry respondsToSelector:closingSel]||![entry respondsToSelector:setClosingSel])return;
        if(!((BOOL(*)(id,SEL))objc_msgSend)(entry,closingSel))return;
        ((void(*)(id,SEL,BOOL))objc_msgSend)(entry,setClosingSel,NO);
        // No configuration notification: that dismisses an open deck.
    });
}
static NSDictionary *NativeTask(NSDictionary *guest) {
    if(![guest isKindOfClass:NSDictionary.class] || ![guest[@"path"] isKindOfClass:NSString.class] ||
       ![guest[@"uuid"] isKindOfClass:NSString.class]) return nil;
    Class manager=NativeManager();SEL query=NSSelectorFromString(@"orbitTaskForBundleId:dataUUID:");
    id task=[manager respondsToSelector:query]?((id(*)(id,SEL,id,id))objc_msgSend)(manager,query,guest[@"path"],guest[@"uuid"]):nil;
    return [task isKindOfClass:NSDictionary.class]?task:nil;
}
static BOOL TaskPathComponent(id value) {
    return [value isKindOfClass:NSString.class] && [value length] &&
        ![value isEqualToString:@"."] && ![value isEqualToString:@".."] &&
        [value rangeOfString:@"/"].location==NSNotFound && [value rangeOfString:@"\\"].location==NSNotFound;
}
static NSString *CanonicalFolder(id path) {
    if(![path isKindOfClass:NSString.class] || ![path length]) return nil;
    return [[path stringByStandardizingPath] stringByResolvingSymlinksInPath];
}
static BOOL MatchingNativeTask(NSDictionary *guest,NSDictionary *task) {
    NSString *folder=CanonicalFolder(guest[@"folder"]);
    return folder.length && [task[@"running"] boolValue] && [task[@"bundle"] isEqual:guest[@"path"]] &&
        [task[@"container"] isEqual:guest[@"uuid"]] && [folder isEqual:CanonicalFolder(task[@"folder"])];
}
static NSString *AutomaticPiPIdentity(NSDictionary *guest) {
    if(![guest isKindOfClass:NSDictionary.class] || [guest[@"builtin"] boolValue]) return nil;
    id identity=guest[@"identity"];
    if(![identity isKindOfClass:NSString.class]) return nil;
    NSArray *parts=[identity componentsSeparatedByString:@"/"];
    if(parts.count!=2 || ![@[@"private",@"shared"] containsObject:parts[0]] ||
       !TaskPathComponent(parts[1]) || ![parts[1] isEqual:guest[@"path"]]) return nil;
    return identity;
}
static void RefreshAutomaticPiP(void) {
    Class automatic=NSClassFromString(@"LCOrbitAutomaticPiP");
    SEL refresh=NSSelectorFromString(@"refresh");
    if([automatic respondsToSelector:refresh]) ((void(*)(id,SEL))objc_msgSend)(automatic,refresh);
}
static void SetVisible(id window,BOOL visible) {
    id scene=Call(window,@"appSceneVC");
    SEL pip=NSSelectorFromString(@"shouldIgnoreSceneUpdates");
    if([scene respondsToSelector:pip] && ((BOOL(*)(id,SEL))objc_msgSend)(scene,pip)) return;
    SEL selector=NSSelectorFromString(@"orbit_setVisible:");
    if([window respondsToSelector:selector]) ((void(*)(id,SEL,BOOL))objc_msgSend)(window,selector,visible);
}
static void FinishLaunch(NSUUID *token,NSNumber *pid,NSError *error) {
    if(PendingLaunch!=token) return;
    PendingLaunch=nil;
    PendingGuest=nil;
    if(!error && pid.intValue>0) { RefreshAutomaticPiP();return; }
    if(!error) Fail(&error,@"LC 未返回有效的多任务进程，请从 LC 检查应用。 ");
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskLaunchFailedNotification
        object:LCOrbitMultitask.class userInfo:@{@"error":error}];
}
// ---- Video-only auto pause/resume -------------------------------------
// Native iOS pauses video when an app leaves the foreground and the
// player resumes on return; music with background audio keeps playing.
// In LC multitask the guest is a separate LiveProcess whose scene the
// host only hid (view hidden, FBScene foreground stayed YES), so the
// guest never resigned active and video kept sounding on the host page.
// The previous MediaRemote now-playing classification proved ineffective
// on device (players here do not register usable now-playing info).
//
// Two native-equivalent layers now do the work:
//   1. Host side (LCOrbitMultitaskUI): hiding a guest sends its scene
//      to background (setForeground:NO), activating sends foreground
//      YES, so the guest gets real resign/background lifecycle.
//   2. Guest side (this file, injected into the guest process): hook
//      AVPlayer play/pause/setRate:, remember players whose current
//      item has a video track, pause exactly those when the host
//      signals backgrounding (scoped Darwin notification) or the app
//      enters background, and resume only the ones we paused when
//      foregrounded again. Audio-only items (music/podcast) have no
//      video track and are never touched. A manual pause clears the
//      auto-paused record, so returning never resumes it.
// Players that never use AVPlayer in-process (WKWebView media runs in
// WebKit's process, custom renderers) are out of reach of layer 2 and
// rely on layer 1 lifecycle, like native backgrounding.
static NSHashTable *GuestVideoPlayers;          // weak AVPlayer *
static NSMapTable *GuestAutoPausedPlayers;      // weak player -> {rate,item}
static BOOL GuestVideoSuppressManualClear;
static BOOL GuestVideoControllerStarted;

static BOOL GuestPlayerIsVideo(AVPlayer *player) {
    AVPlayerItem *item=player.currentItem;
    if(!item) return NO;
    for(AVPlayerItemTrack *track in item.tracks) {
        AVAssetTrack *assetTrack=track.assetTrack;
        if(assetTrack && [assetTrack.mediaType isEqualToString:AVMediaTypeVideo])
            return YES;
    }
    // Item tracks can lag the asset (HLS variant switch, just-started
    // item): a video track on the asset itself is still video, even
    // if no item track is enabled/reported yet.
    for(AVAssetTrack *assetTrack in item.asset.tracks) {
        if([assetTrack.mediaType isEqualToString:AVMediaTypeVideo])
            return YES;
    }
    // Tracks may not be loaded yet for a just-started item.
    return !CGSizeEqualToSize(item.presentationSize,CGSizeZero);
}
static void GuestRegisterPlayer(AVPlayer *player) {
    if(!player) return;
    @synchronized(LCOrbitMultitask.class) {
        if(!GuestVideoPlayers)
            GuestVideoPlayers=[NSHashTable weakObjectsHashTable];
        [GuestVideoPlayers addObject:player];
    }
}
static void GuestClearAutoPaused(AVPlayer *player) {
    if(GuestVideoSuppressManualClear || !player) return;
    @synchronized(LCOrbitMultitask.class) {
        [GuestAutoPausedPlayers removeObjectForKey:player];
    }
}
static void GuestRecordAutoPaused(AVPlayer *player) {
    @synchronized(LCOrbitMultitask.class) {
        if(!GuestAutoPausedPlayers)
            GuestAutoPausedPlayers=[NSMapTable weakToStrongObjectsMapTable];
        [GuestAutoPausedPlayers setObject:@{@"rate":@(player.rate),
                                             @"item":player.currentItem ?: [NSNull null]}
                                   forKey:player];
    }
}
// Music first-leave self-recovery (only addition on bc6d01f8):
// strict audio = audio track and positively NOT video. The old
// "no ENABLED video track" test dual-classified video players whose
// video track was disabled/unreported: they entered the music
// desired-playing recovery and could be played back in the
// background after the leave pause. Classification is exclusive.
static BOOL GuestPlayerIsStrictAudio(AVPlayer *player) {
    AVPlayerItem *item=player.currentItem;
    if(!item) return NO;
    if(GuestPlayerIsVideo(player)) return NO;
    BOOL hasAudio=NO;
    for(AVPlayerItemTrack *track in item.tracks) {
        if(track.isEnabled && track.assetTrack &&
           [track.assetTrack.mediaType isEqualToString:AVMediaTypeVideo])
            return NO;
        if(track.assetTrack &&
           [track.assetTrack.mediaType isEqualToString:AVMediaTypeAudio])
            hasAudio=YES;
    }
    // Item tracks can lag the asset on a just-started item (the
    // first leave): an audio track on the asset itself is the same
    // positive music evidence GuestPlayerIsVideo already accepts
    // for video. Exclusivity holds -- any video track anywhere
    // returned NO above via GuestPlayerIsVideo, so a video asset
    // can never become strict audio through this.
    if(!hasAudio) {
        for(AVAssetTrack *assetTrack in item.asset.tracks) {
            if([assetTrack.mediaType isEqualToString:AVMediaTypeAudio]) {
                hasAudio=YES;
                break;
            }
        }
    }
    return hasAudio;
}
// Unknown = tracks not loaded yet (custom/long-form players):
// arbitration pauses it, so it must be recorded for resume or
// selection can never restart it. Strict audio (audio track, no
// video) is the only kind never auto-resumed.
static BOOL GuestPlayerIsUnknown(AVPlayer *player) {
    return player.currentItem && !GuestPlayerIsVideo(player) &&
        !GuestPlayerIsStrictAudio(player);
}
static NSTimeInterval GuestAudioArbitrationUntil;
// Selection race: resuming the picked guest fires its play hook,
// which broadcasts guest-video-playing; the picked guest receives
// its own broadcast before its scene reaches Active, so the Active
// guard failed and it paused itself + deactivated its session.
// A foreground/resume stamp makes the broadcast a no-op for the
// guest that was just selected.
static NSTimeInterval GuestForegroundUntil;
// Native lifecycle order is WillResignActive / sceneWillDeactivate
// (applicationState STILL Active, scene ForegroundInactive) and only
// then DidEnterBackground. Video apps pause themselves in the resign
// phase; classifying that pause by applicationState alone mistook it
// for a manual pause and cleared the auto-paused record, so nothing
// was left to resume on return -- from the deck or the host alike.
// Leaving = resign window, non-Active state, or no ForegroundActive
// scene. A manual pause in a truly active scene still clears.
static NSTimeInterval GuestLeavingUntil;
// Priority race (时好时坏): host commands travel as separate Darwin
// notifications, which carry no sequence and can be delivered to the
// guest main queue in the opposite order they were posted. A stale
// background/arbitration signal posted before a selection could land
// AFTER the foreground/resume signal, clear the foreground grant and
// pause the just-selected guest, with no later trigger left to resume
// it; a stale foreground signal could likewise land after leaving and
// restart video in the background. Native iOS has no such race: the
// scene state itself is the priority. So every signal is judged
// against the guest's CURRENT scene/state at delivery, and a signal
// that contradicts it is deferred once and re-judged, instead of
// being obeyed blindly in arrival order.
static NSTimeInterval GuestInterruptionUntil;
// Music authority model: leaving for the host is NOT authority to
// pause strict-audio music. Only a manual pause in the foreground
// and multi-guest arbitration (another guest taking the foreground
// / foreground video playing) may stop it. So at leave time we
// snapshot which strict-audio players were playing ("desired
// playing"); if such a player is stopped during the leaving window
// by anyone else -- the app pausing itself in the resign phase
// before background-audio state is established (the first-leave
// bug: that pause could land before our resign observers ran, was
// classified manual, and no recovery was ever scheduled), a late
// lifecycle pause, or a session teardown -- bounded checks restore
// it. Manual pause/play in the foreground, arbitration, returning
// to the foreground, and interruption-ended without shouldResume
// all clear the record, so recovery can never fight the user, the
// foreground guest, or the system.
static NSMapTable *GuestAudioDesiredPlayers;   // weak player -> item
static BOOL GuestInterruptionActive;
// Host-signal-authoritative background state. In fullscreen multitask
// the host hides the guest window but the guest scene can stay
// ForegroundActive and applicationState Active, so scene/state checks
// alone read "foreground" while the user is back on the host page:
// music recovery cleared its record as "back in foreground" and the
// unknown-player recheck abandoned video still sounding. The host
// background/foreground signal is the authority for "user left /
// returned"; scene state is only a fallback when no signal arrived.
static BOOL GuestHostBackgrounded;
// Minimal guest-side diagnostic: one append-only log in the shared
// app group, capped, so a still-failing test can show whether hooks
// installed, signals arrived, and how players classified.
static void GuestAVLog(NSString *event) {
    @try {
        NSString *group=[LCOrbitHost appGroupPath];
        NSString *dir=group.length?[group stringByAppendingPathComponent:
            @"LiveContainer/LCOrbit"]:nil;
        if(!dir) return;
        [NSFileManager.defaultManager createDirectoryAtPath:dir
            withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *file=[dir stringByAppendingPathComponent:@"av-diagnostic.log"];
        NSDictionary *attrs=[NSFileManager.defaultManager
            attributesOfItemAtPath:file error:nil];
        if([attrs[NSFileSize] unsignedLongLongValue]>65536)
            [NSFileManager.defaultManager removeItemAtPath:file error:nil];
        NSString *line=[NSString stringWithFormat:@"%@ %@ %@\n",
            [NSDate date], NSBundle.mainBundle.bundlePath.lastPathComponent, event];
        NSFileHandle *handle=[NSFileHandle fileHandleForWritingAtPath:file];
        if(!handle) {
            [line writeToFile:file atomically:NO
                encoding:NSUTF8StringEncoding error:nil];
            return;
        }
        [handle seekToEndOfFile];
        [handle writeData:[line dataUsingEncoding:NSUTF8StringEncoding]];
        [handle closeFile];
    } @catch(id exception) {}
}
static void GuestClearAudioDesired(AVPlayer *player) {
    if(!player) return;
    @synchronized(LCOrbitMultitask.class) {
        [GuestAudioDesiredPlayers removeObjectForKey:player];
    }
}
static void GuestClearAllAudioDesired(void) {
    @synchronized(LCOrbitMultitask.class) {
        [GuestAudioDesiredPlayers removeAllObjects];
    }
}
// Returns YES when this is a new record (caller schedules checks).
// Video never enters music recovery, whatever the caller classified.
static BOOL GuestRecordAudioDesired(AVPlayer *player) {
    if(!player || GuestPlayerIsVideo(player)) return NO;
    @synchronized(LCOrbitMultitask.class) {
        if(!GuestAudioDesiredPlayers)
            GuestAudioDesiredPlayers=[NSMapTable weakToStrongObjectsMapTable];
        id item=player.currentItem ?: [NSNull null];
        if([[GuestAudioDesiredPlayers objectForKey:player] isEqual:item])
            return NO;
        [GuestAudioDesiredPlayers setObject:item forKey:player];
        return YES;
    }
}
static BOOL GuestHasAudioDesired(AVPlayer *player,AVPlayerItem *item) {
    @synchronized(LCOrbitMultitask.class) {
        id record=[GuestAudioDesiredPlayers objectForKey:player];
        if(!record) return NO;
        return record==[NSNull null] || !item ||
            record==(id)item;
    }
}
static void GuestScheduleAudioResume(AVPlayer *player);
static void GuestScheduleUnknownRecheck(AVPlayer *player);
// First-leave suspension guard: on the first leave the guest may not
// have background audio established yet, so the system can suspend
// the process as soon as the scene backgrounds and the bounded
// recovery timers below never fire -- music stayed paused, and only
// the second leave (background audio established) worked. Hold a
// short background-task assertion across the leaving window so the
// process stays runnable until recovery has run / background audio
// is established. Bounded: ends itself after the recovery window.
static UIBackgroundTaskIdentifier GuestAudioBgTask=(UIBackgroundTaskIdentifier)-1; // UIBackgroundTaskInvalid
static void GuestBeginAudioBgAssertion(void) {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestBeginAudioBgAssertion(); });
        return;
    }
    if(GuestAudioBgTask!=UIBackgroundTaskInvalid) return;
    __block UIBackgroundTaskIdentifier task=UIBackgroundTaskInvalid;
    task=[UIApplication.sharedApplication
        beginBackgroundTaskWithName:@"LCOrbit.MusicFirstLeave"
        expirationHandler:^{
            if(GuestAudioBgTask==task) GuestAudioBgTask=UIBackgroundTaskInvalid;
            [UIApplication.sharedApplication endBackgroundTask:task];
        }];
    GuestAudioBgTask=task;
    if(task==UIBackgroundTaskInvalid) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(6*NSEC_PER_SEC)),
                   dispatch_get_main_queue(),^{
        if(GuestAudioBgTask==task) {
            GuestAudioBgTask=UIBackgroundTaskInvalid;
            [UIApplication.sharedApplication endBackgroundTask:task];
        }
    });
}
static BOOL GuestIsForegroundActive(void) {
    if(UIApplication.sharedApplication.applicationState!=
       UIApplicationStateActive) return NO;
    BOOL anyScene=NO;
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(scene.activationState==UISceneActivationStateForegroundActive)
            return YES;
        anyScene=YES;
    }
    return !anyScene;
}
static BOOL GuestIsLeavingOrInactive(void) {
    // An audio-session interruption (another guest activating its
    // session first) makes the app pause itself while still Active;
    // that is a system pause to resume from, not a manual pause.
    if([NSDate timeIntervalSinceReferenceDate]<GuestInterruptionUntil) return YES;
    if([NSDate timeIntervalSinceReferenceDate]<GuestLeavingUntil) return YES;
    if(UIApplication.sharedApplication.applicationState!=
       UIApplicationStateActive) return YES;
    BOOL anyScene=NO;
    for(UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if(scene.activationState==UISceneActivationStateForegroundActive)
            return NO;
        anyScene=YES;
    }
    return anyScene;
}
// Snapshot at resign, before the app pauses itself: record what was
// playing so return can resume it even if the app's own pause lands
// before our background signal. Record only -- pausing stays with
// the app / GuestPauseVideoPlayers, strict-audio music untouched.
static void GuestSnapshotPlayingForResume(void) {
    GuestLeavingUntil=[NSDate timeIntervalSinceReferenceDate]+2;
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestSnapshotPlayingForResume(); });
        return;
    }
    NSArray *players=nil;
    @synchronized(LCOrbitMultitask.class) { players=GuestVideoPlayers.allObjects; }
    for(AVPlayer *player in players) {
        if(player.rate<=0 || player.isExternalPlaybackActive) continue;
        if(GuestPlayerIsUnknown(player)) {
            // Could be music whose tracks have not reported yet:
            // keep the process runnable and let the recheck convert
            // it to music recovery once classified, instead of
            // only writing a video auto-paused record.
            GuestRecordAutoPaused(player);
            GuestBeginAudioBgAssertion();
            GuestScheduleUnknownRecheck(player);
        }
        else if(GuestPlayerIsVideo(player))
            GuestRecordAutoPaused(player);
        else if(GuestPlayerIsStrictAudio(player) &&
                GuestRecordAudioDesired(player)) {
            // Assertion only for music recovery, never to keep a
            // video guest runnable after leaving.
            GuestBeginAudioBgAssertion();
            GuestScheduleAudioResume(player);
        }
    }
}
// Audio-only snapshot for the host background signal, which is
// posted before the guest is hidden/backgrounded: the earliest
// point where music is still certainly playing. Stamp the leaving
// window here too: without it, the app pausing itself in the resign
// phase (applicationState/scene still foreground, our resign
// observer not yet run) was classified as a manual pause and the
// pause hook CLEARED this desired record, so recovery found
// nothing -- the first-leave bug surviving the snapshot. A stale
// signal is still safe: recovery checks clear the record if the
// guest turns out to still be foreground, and a manual pause after
// returning to the foreground finds no record (cleared on entry).
static void GuestSnapshotAudioDesired(void) {
    GuestLeavingUntil=[NSDate timeIntervalSinceReferenceDate]+2;
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestSnapshotAudioDesired(); });
        return;
    }
    NSArray *players=nil;
    @synchronized(LCOrbitMultitask.class) { players=GuestVideoPlayers.allObjects; }
    BOOL found=NO;
    NSUInteger strictCount=0,unknownCount=0,videoCount=0;
    for(AVPlayer *player in players) {
        if(player.rate<=0 || player.isExternalPlaybackActive) continue;
        if(GuestPlayerIsStrictAudio(player)) {
            found=YES;
            strictCount++;
            if(GuestRecordAudioDesired(player))
                GuestScheduleAudioResume(player);
        } else if(GuestPlayerIsUnknown(player)) {
            // Possible music with unreported tracks: assertion +
            // recheck so a self-pause converts to recovery once
            // classified, instead of falling through unrecorded.
            unknownCount++;
            GuestRecordAutoPaused(player);
            GuestScheduleUnknownRecheck(player);
        } else if(GuestPlayerIsVideo(player)) {
            videoCount++;
        }
    }
    GuestAVLog([NSString stringWithFormat:
        @"snapshot players=%lu strict=%lu unknown=%lu video=%lu",
        (unsigned long)players.count,(unsigned long)strictCount,
        (unsigned long)unknownCount,(unsigned long)videoCount]);
    if(found || unknownCount) {
        GuestBeginAudioBgAssertion();
        // Establish the playback session before resign, while still
        // foreground, so background audio is in place when the scene
        // backgrounds instead of being negotiated after the pause.
        AVAudioSession *session=AVAudioSession.sharedInstance;
        if([session.category isEqualToString:AVAudioSessionCategoryPlayback] ||
           [session.category isEqualToString:AVAudioSessionCategoryPlayAndRecord])
            [session setActive:YES error:nil];
    }
}
static void GuestScheduleAudioResume(AVPlayer *player) {
    AVPlayerItem *item=player.currentItem;
    __weak AVPlayer *weakPlayer=player;
    NSArray *delays=@[@0.4,@1.2,@2.5,@4.0];
    for(NSUInteger i=0;i<delays.count;i++) {
        BOOL last=(i==delays.count-1);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
            (int64_t)([delays[i] doubleValue]*NSEC_PER_SEC)),
                       dispatch_get_main_queue(),^{
            AVPlayer *strongPlayer=weakPlayer;
            if(!strongPlayer) return;
            // No desired record: manual pause, arbitration, or a
            // foreground return already exercised authority.
            if(!GuestHasAudioDesired(strongPlayer,item)) return;
            // Foreground video arbitration paused background music
            // on purpose: self-recovery must not revive it.
            if([NSDate timeIntervalSinceReferenceDate]<GuestAudioArbitrationUntil) {
                GuestClearAudioDesired(strongPlayer);
                return;
            }
            // Back in the foreground the app/user owns playback.
            // But a hidden fullscreen guest can keep a
            // ForegroundActive scene: only the host foreground
            // signal (clearing GuestHostBackgrounded) or a truly
            // foreground scene with no host backgrounding counts.
            if(!GuestHostBackgrounded && GuestIsForegroundActive()) {
                GuestClearAudioDesired(strongPlayer);
                return;
            }
            // A system interruption (call/Siri/another session) owns
            // playback until it ends; interruption-ended re-checks
            // or cancels per shouldResume, so keep the record here
            // even past the last bounded check.
            if(GuestInterruptionActive) return;
            // Still playing: keep the record until the last check,
            // a late lifecycle pause may still land in the window.
            if(strongPlayer.rate>0) {
                if(last) GuestClearAudioDesired(strongPlayer);
                return;
            }
            if(item && strongPlayer.currentItem!=item) {
                GuestClearAudioDesired(strongPlayer);
                return;
            }
            // Became positively video: video logic owns it now.
            // Unknown is allowed -- it was strict audio at snapshot
            // and tracks can report transiently while stopped.
            if(GuestPlayerIsVideo(strongPlayer)) {
                GuestClearAudioDesired(strongPlayer);
                return;
            }
            // An auto-paused (video) record on this player means
            // video logic paused it on purpose: music recovery must
            // never play it back in the background.
            BOOL hasAutoPaused=NO;
            @synchronized(LCOrbitMultitask.class) {
                hasAutoPaused=[GuestAutoPausedPlayers objectForKey:strongPlayer]!=nil;
            }
            if(hasAutoPaused) {
                GuestClearAudioDesired(strongPlayer);
                return;
            }
            AVAudioSession *session=AVAudioSession.sharedInstance;
            if([session.category isEqualToString:AVAudioSessionCategoryPlayback] ||
               [session.category isEqualToString:AVAudioSessionCategoryPlayAndRecord])
                [session setActive:YES error:nil];
            GuestClearAutoPaused(strongPlayer);
            GuestVideoSuppressManualClear=YES;
            [strongPlayer play];
            GuestVideoSuppressManualClear=NO;
            GuestAVLog([NSString stringWithFormat:
                @"music-recovery play rate=%.2f",strongPlayer.rate]);
            if(strongPlayer.rate>0 || last)
                GuestClearAudioDesired(strongPlayer);
        });
    }
}
// Unknown-classification recheck, shared by the leave pause, the
// resign snapshot, and the app pausing itself while leaving.
// Unknown at first leave is where music fell through every path:
// the snapshot only recorded strict audio, the self-pause hook
// only wrote a video auto-paused record, and the old recheck
// returned early once the app had paused the player -- so an
// unknown music player that stopped itself was never recovered,
// while unknown video is now stopped here (video fix, locked).
// Once tracks report: strict audio converts to music recovery
// even if already stopped; video or still-unknown still sounding
// is paused; video/unknown already stopped keeps its auto-paused
// record for return-resume and is never played in the background.
static void GuestScheduleUnknownRecheck(AVPlayer *player) {
    AVPlayerItem *item=player.currentItem;
    __weak AVPlayer *weakPlayer=player;
    for(NSNumber *delay in @[@0.4,@1.2,@2.5]) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
            (int64_t)(delay.doubleValue*NSEC_PER_SEC)),
                       dispatch_get_main_queue(),^{
            AVPlayer *strongPlayer=weakPlayer;
            if(!strongPlayer || strongPlayer.isExternalPlaybackActive)
                return;
            if(item && strongPlayer.currentItem!=item) return;
            if(!GuestHostBackgrounded && GuestIsForegroundActive())
                return;
            if(GuestPlayerIsStrictAudio(strongPlayer)) {
                // Arbitration displaced this music on purpose: do
                // not convert it back into recovery afterwards.
                if([NSDate timeIntervalSinceReferenceDate]<
                   GuestAudioArbitrationUntil) return;
                GuestClearAutoPaused(strongPlayer);
                if(GuestRecordAudioDesired(strongPlayer)) {
                    GuestAVLog(@"unknown-recheck strict-audio recovery");
                    GuestBeginAudioBgAssertion();
                    GuestScheduleAudioResume(strongPlayer);
                }
                return;
            }
            if(strongPlayer.rate<=0) return; // stopped: auto record stands
            GuestAVLog(@"unknown-recheck pause");
            GuestRecordAutoPaused(strongPlayer);
            GuestClearAudioDesired(strongPlayer);
            GuestVideoSuppressManualClear=YES;
            [strongPlayer pause];
            GuestVideoSuppressManualClear=NO;
        });
    }
}
static void GuestPauseVideoPlayersNow(void) {
    GuestForegroundUntil=0; // leaving: foreground grant ends
    GuestLeavingUntil=[NSDate timeIntervalSinceReferenceDate]+2;
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestPauseVideoPlayersNow(); });
        return;
    }
    NSArray *players=nil;
    @synchronized(LCOrbitMultitask.class) {
        players=GuestVideoPlayers.allObjects;
        if(!GuestAutoPausedPlayers)
            GuestAutoPausedPlayers=[NSMapTable weakToStrongObjectsMapTable];
    }
    GuestAVLog([NSString stringWithFormat:
        @"pause-now players=%lu hostBg=%d fgActive=%d",
        (unsigned long)players.count,GuestHostBackgrounded,
        GuestIsForegroundActive()]);
    for(AVPlayer *player in players) {
        if(player.rate<=0 || player.isExternalPlaybackActive) continue;
        GuestAVLog([NSString stringWithFormat:
            @" player rate=%.2f video=%d strictAudio=%d unknown=%d",
            player.rate,GuestPlayerIsVideo(player),
            GuestPlayerIsStrictAudio(player),GuestPlayerIsUnknown(player)]);
        if(GuestPlayerIsUnknown(player)) {
            // Tracks not loaded: could be music, so never pause it
            // here (music baseline), but record it -- if the app or
            // arbitration pauses it while away, return can resume.
            // Bounded recheck: once tracks report, a video player
            // still sounding in the background is paused, a strict
            // audio player moves to music desired-playing recovery.
            GuestRecordAutoPaused(player);
            GuestScheduleUnknownRecheck(player);
            continue;
        }
        if(!GuestPlayerIsVideo(player)) {
            // Music: never pause it ourselves, but snapshot the
            // desired-playing state so a stop during this leaving
            // episode (app lifecycle pause, session teardown) is
            // restored by the bounded checks.
            if(GuestPlayerIsStrictAudio(player) &&
               GuestRecordAudioDesired(player))
                GuestScheduleAudioResume(player);
            continue;
        }
        GuestRecordAutoPaused(player);
        GuestVideoSuppressManualClear=YES;
        [player pause];
        GuestVideoSuppressManualClear=NO;
    }
}
// Lifecycle (DidEnterBackground) and classic in-process pauses are
// authoritative: the guest really is leaving.
static void GuestPauseVideoPlayers(void) {
    GuestHostBackgrounded=YES; // real lifecycle backgrounding
    GuestPauseVideoPlayersNow();
}
// Host background SIGNAL: posted before the host hides/backgrounds
// the scene. The old 0.3s defer-and-recheck dropped the pause
// whenever the scene had not finished backgrounding within the
// window (or stayed ForegroundActive), and no later trigger was
// guaranteed -- video kept sounding on the host page while music
// (snapshot + recovery) was the thing that stopped: exactly
// backwards. The signal itself is the host's leave intent, so
// pause video NOW. Stale-signal safety comes from the foreground
// grant stamp instead: a signal delivered after a re-selection's
// foreground signal finds the stamp active and is dropped; one
// delivered before it pauses, then the foreground signal resumes.
static void GuestPauseVideoPlayersFromSignal(void) {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestPauseVideoPlayersFromSignal(); });
        return;
    }
    GuestAVLog(@"signal background");
    if([NSDate timeIntervalSinceReferenceDate]<GuestForegroundUntil &&
       GuestIsForegroundActive() && !GuestHostBackgrounded)
        return; // stale: just re-selected, foreground owns playback
    GuestHostBackgrounded=YES;
    // Snapshot desired-playing music NOW, before pausing video and
    // before the scene backgrounds: on the first leave the app may
    // pause itself in the resign phase, before any later snapshot
    // point could still see it playing.
    GuestSnapshotAudioDesired();
    GuestPauseVideoPlayersNow();
}
// Multi-guest arbitration: the foreground guest is exclusive. Every
// other guest pauses all playback (video recorded for resume on
// switch-back, audio not auto-resumed) and yields its playback
// session so custom engines stop too. The scoped host signal is
// only sent to non-active guests, so it is trusted even when a
// hidden guest's scene was kept foreground (applicationState still
// Active); the broadcast video-playing signal keeps the Active
// guard so the foreground poster never pauses itself.
static void GuestArbitrationPauseAudio(BOOL scoped,BOOL deferred) {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestArbitrationPauseAudio(scoped,deferred); });
        return;
    }
    // Foreground grant: a guest just selected from the background
    // holds playback permission for 2s. A scoped arbitration signal
    // posted before the selection (stale) must not revoke it; the
    // stamp is cleared the moment this guest leaves again, so a
    // genuinely backgrounded guest is never shielded by it.
    if([NSDate timeIntervalSinceReferenceDate]<GuestForegroundUntil)
        return; // we are the foreground / just-selected guest
    if(!scoped &&
       UIApplication.sharedApplication.applicationState==UIApplicationStateActive)
        return;
    // Order inversion: arbitration posted for the PREVIOUS selection
    // can arrive before this guest's own foreground signal, so the
    // grant stamp is not set yet even though the scene is already
    // foreground-active. Defer once: the foreground signal lands in
    // the window and shields us; a genuinely hidden guest (scene
    // kept foreground, no selection coming) is paused on recheck.
    if(scoped && !deferred && GuestIsForegroundActive() &&
       UIApplication.sharedApplication.connectedScenes.count) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
            (int64_t)(0.3*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
            GuestArbitrationPauseAudio(YES,YES);
        });
        return;
    }
    GuestAVLog(@"arbitration pause");
    GuestHostBackgrounded=YES;
    GuestAudioArbitrationUntil=[NSDate timeIntervalSinceReferenceDate]+3;
    // Arbitration is authority to stop background music: cancel
    // any desired-playing recovery so it cannot revive music the
    // foreground guest/video just displaced.
    GuestClearAllAudioDesired();
    NSArray *players=nil;
    @synchronized(LCOrbitMultitask.class) { players=GuestVideoPlayers.allObjects; }
    for(AVPlayer *player in players) {
        if(player.rate<=0 || player.isExternalPlaybackActive) continue;
        if(GuestPlayerIsVideo(player)||GuestPlayerIsUnknown(player)) GuestRecordAutoPaused(player);
        else GuestClearAutoPaused(player);
        GuestVideoSuppressManualClear=YES;
        [player pause];
        GuestVideoSuppressManualClear=NO;
    }
    AVAudioSession *session=AVAudioSession.sharedInstance;
    if([session.category isEqualToString:AVAudioSessionCategoryPlayback] ||
       [session.category isEqualToString:AVAudioSessionCategoryPlayAndRecord])
        [session setActive:NO
               withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                     error:nil];
}
static void GuestPostVideoPlaying(void) {
    if(UIApplication.sharedApplication.applicationState!=UIApplicationStateActive)
        return;
    static NSTimeInterval lastPost;
    NSTimeInterval now=[NSDate timeIntervalSinceReferenceDate];
    if(now-lastPost<1) return;
    lastPost=now;
    CFNotificationCenterPostNotification(CFNotificationCenterGetDarwinNotifyCenter(),
        CFSTR("com.dompling.lcorbit.guest-video-playing"),NULL,NULL,YES);
}
static void GuestResumeVideoPlayersAttempt(int attempt) {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{ GuestResumeVideoPlayersAttempt(attempt); });
        return;
    }
    // Stale foreground signal: posted at selection but delivered
    // after the user already left again. Playing now would restart
    // video in the background and set a grant stamp shielding this
    // background guest from arbitration. WillEnterForeground also
    // fires while state is still Background, so defer bounded and
    // re-judge: a real return reaches Inactive/Active and resumes,
    // a stale signal stays Background, keeps its record, and never
    // touches the session.
    if(UIApplication.sharedApplication.applicationState==
       UIApplicationStateBackground) {
        if(attempt<3) {
            double delay=attempt==0?0.15:(attempt==1?0.3:0.45);
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                (int64_t)(delay*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
                GuestResumeVideoPlayersAttempt(attempt+1);
            });
        }
        return;
    }
    GuestHostBackgrounded=NO;
    GuestForegroundUntil=[NSDate timeIntervalSinceReferenceDate]+3;
    GuestAudioArbitrationUntil=0;
    GuestLeavingUntil=0;
    // Foreground episode: desired-playing recovery no longer
    // applies, the app/user owns playback from here.
    GuestClearAllAudioDesired();
    // Grant playback permission explicitly: arbitration deactivated
    // this guest's session while it was backgrounded, and play alone
    // does not reliably reactivate it, so the selected guest could
    // enter with no audio permission and never load/play.
    AVAudioSession *session=AVAudioSession.sharedInstance;
    if([session.category isEqualToString:AVAudioSessionCategoryPlayback] ||
       [session.category isEqualToString:AVAudioSessionCategoryPlayAndRecord])
        [session setActive:YES error:nil];
    NSArray *players=nil;
    @synchronized(LCOrbitMultitask.class) {
        players=[GuestAutoPausedPlayers keyEnumerator].allObjects;
    }
    for(AVPlayer *player in players) {
        NSDictionary *record=nil;
        @synchronized(LCOrbitMultitask.class) {
            record=[GuestAutoPausedPlayers objectForKey:player];
        }
        if(!record || player.rate>0) {
            GuestClearAutoPaused(player);
            continue;
        }
        id item=record[@"item"];
        if(item!=[NSNull null] && player.currentItem!=(AVPlayerItem *)item &&
           !(player.currentItem &&
             (GuestPlayerIsVideo(player)||GuestPlayerIsUnknown(player)))) {
            GuestClearAutoPaused(player);
            continue; // media gone / became strict audio: do not resume
        }
        // Item replaced while away (next episode / rebuilt player
        // item on foreground): the record only exists because we
        // auto-paused, so continuing the current video item is the
        // native return behaviour, not a manual-play override.
        float rate=[record[@"rate"] floatValue];
        GuestVideoSuppressManualClear=YES;
        if(rate>0 && rate!=1) [player setRate:rate]; else [player play];
        GuestVideoSuppressManualClear=NO;
        if(player.rate>0) { GuestClearAutoPaused(player); continue; }
        // Scene/session may not be granted yet at selection time:
        // keep the record and retry bounded instead of consuming it
        // on a play that silently did nothing.
        __weak AVPlayer *weakPlayer=player;
        for(NSNumber *delay in @[@0.15,@0.45,@0.9]) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                (int64_t)(delay.doubleValue*NSEC_PER_SEC)),
                           dispatch_get_main_queue(),^{
                AVPlayer *strongPlayer=weakPlayer;
                if(!strongPlayer) return;
                if([NSDate timeIntervalSinceReferenceDate]>=GuestForegroundUntil &&
                   UIApplication.sharedApplication.applicationState!=
                   UIApplicationStateActive)
                    return; // left again: keep record for next entry
                NSDictionary *retryRecord=nil;
                @synchronized(LCOrbitMultitask.class) {
                    retryRecord=[GuestAutoPausedPlayers objectForKey:strongPlayer];
                }
                if(!retryRecord || strongPlayer.rate>0) {
                    GuestClearAutoPaused(strongPlayer);
                    return;
                }
                id retryItem=retryRecord[@"item"];
                if(retryItem!=[NSNull null] &&
                   strongPlayer.currentItem!=(AVPlayerItem *)retryItem &&
                   !(strongPlayer.currentItem &&
                     (GuestPlayerIsVideo(strongPlayer)||
                      GuestPlayerIsUnknown(strongPlayer)))) {
                    GuestClearAutoPaused(strongPlayer);
                    return;
                }
                AVAudioSession *retrySession=AVAudioSession.sharedInstance;
                if([retrySession.category isEqualToString:AVAudioSessionCategoryPlayback] ||
                   [retrySession.category isEqualToString:AVAudioSessionCategoryPlayAndRecord])
                    [retrySession setActive:YES error:nil];
                float retryRate=[retryRecord[@"rate"] floatValue];
                GuestVideoSuppressManualClear=YES;
                if(retryRate>0 && retryRate!=1) [strongPlayer setRate:retryRate];
                else [strongPlayer play];
                GuestVideoSuppressManualClear=NO;
                if(strongPlayer.rate>0) GuestClearAutoPaused(strongPlayer);
            });
        }
    }
}
static void GuestResumeVideoPlayers(void) { GuestResumeVideoPlayersAttempt(0); }
// AVPlayer hooks: registration + manual play/pause clears auto record.
static IMP GuestOriginalPlay,GuestOriginalPause,GuestOriginalSetRate;
static void GuestPlayerPlay(AVPlayer *self,SEL selector) {
    GuestRegisterPlayer(self);
    if(GuestOriginalPlay) ((void(*)(id,SEL))GuestOriginalPlay)(self,selector);
    // Clear the auto-paused record only once playback actually
    // took (rate>0) and not for our own resume play: clearing on
    // a play that silently failed (scene/session not granted yet
    // at selection) consumed the record, so every bounded retry
    // and later foreground trigger found nothing to resume.
    if(!GuestVideoSuppressManualClear && self.rate>0) {
        GuestClearAutoPaused(self);
        // App/user resumed control of music: recovery stands down.
        if(GuestPlayerIsStrictAudio(self)) GuestClearAudioDesired(self);
    }
    if(self.rate>0 && !GuestPlayerIsStrictAudio(self)) GuestPostVideoPlaying();
}
static void GuestPlayerPause(AVPlayer *self,SEL selector) {
    GuestRegisterPlayer(self);
    // The app pausing itself while resigning/backgrounding (scene
    // foreground NO can land before our signal) is an auto-pause to
    // resume on return; a pause while active is manual and clears.
    if(!GuestVideoSuppressManualClear && self.rate>0 &&
       GuestIsLeavingOrInactive() &&
       (GuestPlayerIsVideo(self)||GuestPlayerIsUnknown(self))) {
        GuestRecordAutoPaused(self);
        // Unknown could be music self-pausing on first leave:
        // recheck converts it to recovery once tracks report.
        if(GuestPlayerIsUnknown(self)) {
            GuestBeginAudioBgAssertion();
            GuestScheduleUnknownRecheck(self);
        }
    }
    else {
        if(!GuestVideoSuppressManualClear && self.rate>0 &&
           GuestPlayerIsStrictAudio(self)) {
            if(GuestIsLeavingOrInactive() ||
               GuestHasAudioDesired(self,self.currentItem)) {
                // Stopped during leaving without authority (a desired
                // record only exists from a leave snapshot):
                // desired-playing recovery restores it.
                GuestRecordAudioDesired(self);
                GuestScheduleAudioResume(self);
            } else {
                // Manual pause in the foreground: user authority.
                GuestClearAudioDesired(self);
            }
        }
        GuestClearAutoPaused(self);
    }
    if(GuestOriginalPause) ((void(*)(id,SEL))GuestOriginalPause)(self,selector);
}
static void GuestPlayerSetRate(AVPlayer *self,SEL selector,float rate) {
    GuestRegisterPlayer(self);
    if(rate==0 && !GuestVideoSuppressManualClear && self.rate>0 &&
       GuestIsLeavingOrInactive() &&
       (GuestPlayerIsVideo(self)||GuestPlayerIsUnknown(self))) {
        GuestRecordAutoPaused(self);
        if(GuestPlayerIsUnknown(self)) {
            GuestBeginAudioBgAssertion();
            GuestScheduleUnknownRecheck(self);
        }
    }
    else {
        if(rate==0 && !GuestVideoSuppressManualClear && self.rate>0 &&
           GuestPlayerIsStrictAudio(self)) {
            if(GuestIsLeavingOrInactive() ||
               GuestHasAudioDesired(self,self.currentItem)) {
                GuestRecordAudioDesired(self);
                GuestScheduleAudioResume(self);
            } else {
                GuestClearAudioDesired(self);
            }
        }
        if(rate==0) GuestClearAutoPaused(self);
    }
    if(GuestOriginalSetRate) ((void(*)(id,SEL,float))GuestOriginalSetRate)(self,selector,rate);
    if(rate>0 && !GuestVideoSuppressManualClear && self.rate>0) {
        GuestClearAutoPaused(self); // same failed-play guard as play
        if(GuestPlayerIsStrictAudio(self)) GuestClearAudioDesired(self);
    }
    if(rate>0 && !GuestPlayerIsStrictAudio(self)) GuestPostVideoPlaying();
}
static void GuestInstallPlayerHooks(void) {
    static dispatch_once_t once;
    dispatch_once(&once,^{
        struct { SEL selector; IMP replacement; IMP *original; } hooks[]={
            {@selector(play),(IMP)GuestPlayerPlay,&GuestOriginalPlay},
            {@selector(pause),(IMP)GuestPlayerPause,&GuestOriginalPause},
            {@selector(setRate:),(IMP)GuestPlayerSetRate,&GuestOriginalSetRate},
        };
        for(unsigned i=0;i<sizeof(hooks)/sizeof(hooks[0]);i++) {
            Method method=class_getInstanceMethod(AVPlayer.class,hooks[i].selector);
            if(!method) continue;
            *hooks[i].original=method_getImplementation(method);
            method_setImplementation(method,hooks[i].replacement);
        }
    });
}
// Scoped host->guest signal. Darwin notifications carry no payload, so
// the name carries the installed-app folder and data container, exactly
// like the existing guest activation signal.
static BOOL GuestSignalComponent(NSString *value) {
    return [value isKindOfClass:NSString.class] && value.length &&
        [value isEqualToString:value.lastPathComponent] &&
        [value rangeOfString:@"/"].location==NSNotFound;
}
static NSString *GuestVideoSignalName(NSString *bundle,NSString *container,BOOL foreground) {
    if(!GuestSignalComponent(bundle) || !GuestSignalComponent(container)) return nil;
    return [NSString stringWithFormat:@"com.dompling.lcorbit.guest-video-%@.%@.%@",
        foreground?@"foreground":@"background",bundle,container];
}
static void PostGuestVideoSignal(NSString *bundle,NSString *container,BOOL foreground) {
    NSString *name=GuestVideoSignalName(bundle,container,foreground);
    if(!name) return;
    CFNotificationCenterPostNotification(CFNotificationCenterGetDarwinNotifyCenter(),
        (__bridge CFStringRef)name,NULL,NULL,YES);
}
static NSString *GuestAudioPauseSignalName(NSString *bundle,NSString *container) {
    if(!GuestSignalComponent(bundle) || !GuestSignalComponent(container)) return nil;
    return [NSString stringWithFormat:@"com.dompling.lcorbit.guest-audio-pause.%@.%@",
        bundle,container];
}
static void PostGuestAudioPauseSignal(NSString *bundle,NSString *container) {
    NSString *name=GuestAudioPauseSignalName(bundle,container);
    if(!name) return;
    CFNotificationCenterPostNotification(CFNotificationCenterGetDarwinNotifyCenter(),
        (__bridge CFStringRef)name,NULL,NULL,YES);
}
static void GuestVideoSignalCallback(CFNotificationCenterRef center,void *observer,
                                     CFNotificationName name,const void *object,
                                     CFDictionaryRef userInfo) {
    NSString *signal=(__bridge NSString *)name;
    dispatch_async(dispatch_get_main_queue(),^{
        if([signal containsString:@".guest-video-background."])
            GuestPauseVideoPlayersFromSignal();
        else if([signal containsString:@"guest-audio-pause."])
            GuestArbitrationPauseAudio(YES,NO);
        else if([signal isEqualToString:@"com.dompling.lcorbit.guest-video-playing"])
            GuestArbitrationPauseAudio(NO,NO);
        else
            GuestResumeVideoPlayers();
    });
}
static NSString *GuestOwnInstallPath(void) {
    NSString *name=NSBundle.mainBundle.bundlePath.lastPathComponent;
    return [name hasSuffix:@".app"]?name:nil;
}
static NSString *GuestOwnContainer(void) {
    const char *raw=getenv("HOME");
    NSString *home=raw?[NSString stringWithUTF8String:raw]:nil;
    if([home.stringByDeletingLastPathComponent.lastPathComponent isEqualToString:@"Application"])
        return home.lastPathComponent;
    id fallback=[LCOrbitHost guestInfo][@"LCDataUUID"];
    return [fallback isKindOfClass:NSString.class]?fallback:nil;
}
static LCOrbitTaskWindow *EntryForWindow(id window) {
    if(!window) return nil;
    for(LCOrbitTaskWindow *entry in TaskWindows)
        if(entry.window==window) return entry;
    return nil;
}

@implementation LCOrbitMultitask
+ (void)startGuestVideoAutoPause {
    // Guest processes only (LiveProcess multitask guests and classic
    // guests). The host UI never installs player hooks.
    if([LCOrbitHost isHostUI]) return;
    @synchronized(self) {
        if(GuestVideoControllerStarted) return;
        GuestVideoControllerStarted=YES;
    }
    GuestInstallPlayerHooks();
    NSString *bundle=GuestOwnInstallPath();
    NSString *container=GuestOwnContainer();
    GuestAVLog([NSString stringWithFormat:
        @"guest-start bundle=%@ container=%@",bundle,container]);
    for(NSNumber *foreground in @[@NO,@YES]) {
        NSString *name=GuestVideoSignalName(bundle,container,foreground.boolValue);
        if(name) CFNotificationCenterAddObserver(
            CFNotificationCenterGetDarwinNotifyCenter(),NULL,
            GuestVideoSignalCallback,(__bridge CFStringRef)name,NULL,
            CFNotificationSuspensionBehaviorDeliverImmediately);
    }
    NSString *audioPause=GuestAudioPauseSignalName(bundle,container);
    if(audioPause) CFNotificationCenterAddObserver(
        CFNotificationCenterGetDarwinNotifyCenter(),NULL,
        GuestVideoSignalCallback,(__bridge CFStringRef)audioPause,NULL,
        CFNotificationSuspensionBehaviorDeliverImmediately);
    CFNotificationCenterAddObserver(
        CFNotificationCenterGetDarwinNotifyCenter(),NULL,
        GuestVideoSignalCallback,
        CFSTR("com.dompling.lcorbit.guest-video-playing"),NULL,
        CFNotificationSuspensionBehaviorDeliverImmediately);
    // Real lifecycle as a second trigger (scene background from the
    // host, classic mode leaving, system backgrounding). Manual-pause
    // and music protection live in the pause/resume functions.
    NSNotificationCenter *center=NSNotificationCenter.defaultCenter;
    // Resign/deactivate is where native apps pause video; snapshot
    // the playing players there, before that pause can be mistaken
    // for a manual one. Background then pauses what is still playing.
    for(NSString *name in @[UIApplicationWillResignActiveNotification,
                            UISceneWillDeactivateNotification])
        [center addObserverForName:name object:nil
                             queue:NSOperationQueue.mainQueue
                        usingBlock:^(NSNotification *note){
                            GuestSnapshotPlayingForResume();
                        }];
    [center addObserverForName:UIApplicationDidEnterBackgroundNotification
                        object:nil queue:NSOperationQueue.mainQueue
                    usingBlock:^(NSNotification *note){ GuestPauseVideoPlayers(); }];
    for(NSString *name in @[UIApplicationWillEnterForegroundNotification,
                            UIApplicationDidBecomeActiveNotification,
                            UISceneDidActivateNotification])
        [center addObserverForName:name object:nil
                             queue:NSOperationQueue.mainQueue
                        usingBlock:^(NSNotification *note){
                            GuestAudioArbitrationUntil=0;
                            GuestResumeVideoPlayers();
                        }];
    // Native session priority: another guest activating its playback
    // session interrupts this one and the app pauses itself while
    // still Active. Record that as an auto-pause (snapshot before
    // the pause lands), and on interruption-ended with shouldResume
    // resume only if this guest is the foreground one -- a background
    // guest interrupted by the foreground video must stay paused.
    [center addObserverForName:AVAudioSessionInterruptionNotification
                        object:nil queue:NSOperationQueue.mainQueue
                    usingBlock:^(NSNotification *note){
        AVAudioSessionInterruptionType type=
            [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
        if(type==AVAudioSessionInterruptionTypeBegan) {
            GuestInterruptionActive=YES;
            GuestInterruptionUntil=[NSDate timeIntervalSinceReferenceDate]+5;
            GuestSnapshotPlayingForResume();
            // Snapshot also stamps the leaving window; an interruption
            // is not leaving, so do not let it shield arbitration.
            GuestLeavingUntil=0;
        } else if(type==AVAudioSessionInterruptionTypeEnded) {
            GuestInterruptionActive=NO;
            GuestInterruptionUntil=[NSDate timeIntervalSinceReferenceDate]+2;
            AVAudioSessionInterruptionOptions options=
                [note.userInfo[AVAudioSessionInterruptionOptionKey] unsignedIntegerValue];
            if(!(options&AVAudioSessionInterruptionOptionShouldResume)) {
                // System says do not resume: cancel music recovery.
                GuestClearAllAudioDesired();
            } else if(GuestIsForegroundActive()) {
                GuestResumeVideoPlayers();
            } else {
                // Background music displaced by an interruption the
                // system allows resuming from: re-check desired
                // players (their bounded timers may have expired
                // while the interruption owned playback).
                NSArray *desired=nil;
                @synchronized(LCOrbitMultitask.class) {
                    desired=[GuestAudioDesiredPlayers keyEnumerator].allObjects;
                }
                for(AVPlayer *player in desired)
                    GuestScheduleAudioResume(player);
            }
        }
    }];
}
+ (void)pauseVideoMediaForReturnHomeFromWindow:(id)window bundle:(NSString *)bundle {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{
            [self pauseVideoMediaForReturnHomeFromWindow:window bundle:bundle];
        });
        return;
    }
    // PiP video is intentionally floating over the host: leave it.
    if([LCOrbitHost isHostUI] && [self isPiPActive]) return;
    if(![LCOrbitHost isHostUI]) { // classic guest: pause in-process
        GuestPauseVideoPlayers();
        return;
    }
    LCOrbitTaskWindow *entry=EntryForWindow(window);
    if(entry) {
        PostGuestVideoSignal(entry.bundle,entry.container,NO);
        return;
    }
    // Native task windows / bundle-only callers: signal every running
    // container of that bundle (normally exactly one).
    if(bundle.length) for(LCOrbitTaskWindow *candidate in TaskWindows)
        if([candidate.bundle isEqualToString:bundle])
            PostGuestVideoSignal(candidate.bundle,candidate.container,NO);
}
+ (void)resumeAutoPausedVideoMediaForWindow:(id)window {
    if(!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(),^{
            [self resumeAutoPausedVideoMediaForWindow:window];
        });
        return;
    }
    if(![LCOrbitHost isHostUI]) { // classic guest: resume in-process
        GuestResumeVideoPlayers();
        return;
    }
    LCOrbitTaskWindow *entry=EntryForWindow(window);
    if(entry) PostGuestVideoSignal(entry.bundle,entry.container,YES);
}
+ (void)prewarmTaskHandle:(NSDictionary *)handle {
    if(![LCOrbitHost isHostUI] || !handle) return;
    // No runningTasks rescan on the tap path: the handle already
    // carries window/path/uuid from when the deck was built.
    LCOrbitTaskWindow *entry=EntryForWindow(handle[@"window"]);
    if(entry) PostGuestVideoSignal(entry.bundle,entry.container,YES);
    else PostGuestVideoSignal(handle[@"path"],handle[@"uuid"],YES);
}
+ (BOOL)isEnabled {
    LCOrbitPreferences *defaults=[LCOrbitStorage preferences];
    id module=[defaults objectForKey:@"LCOrbit.module.FloatingMenu.enabled"];
    return [LCOrbitHost isHostUI] && (!module || [module boolValue]) && [defaults boolForKey:EnabledKey];
}
+ (BOOL)isManagingWindows {
    return [self isEnabled] && ![self usesSystemMenu] && SharedDefaults() &&
        ([self usesAdaptiveSwitcher]?![self usesNativeTaskWindows]:[SharedDefaults() integerForKey:@"LCMultitaskMode"]==0);
}
+ (BOOL)usesAdaptiveSwitcher { return [[LCOrbitStorage preferences] integerForKey:SwitcherModeKey]==2; }
+ (BOOL)usesNativeTaskWindows {
    if(![self usesAdaptiveSwitcher]||[self taskSwitcherPresentation]!=1) return NO;
    Class manager=NativeManager();SEL capability=NSSelectorFromString(@"orbitSupportsNativeTaskWindows");
    return [manager respondsToSelector:capability]&&((BOOL(*)(id,SEL))objc_msgSend)(manager,capability);
}
+ (NSInteger)taskSwitcherPresentation {
    id presentation=[[LCOrbitStorage preferences] objectForKey:SwitcherPresentationKey];
    if(presentation) return [presentation integerValue]==1?1:0;
    // Existing installs keep device-based behavior until the user chooses.
    Class device=NSClassFromString(@"UIDevice");
    id current=[device respondsToSelector:@selector(currentDevice)]?((id(*)(id,SEL))objc_msgSend)(device,@selector(currentDevice)):nil;
    NSInteger idiom=[current respondsToSelector:@selector(userInterfaceIdiom)]?
        ((NSInteger(*)(id,SEL))objc_msgSend)(current,@selector(userInterfaceIdiom)):0;
    return idiom==1?1:0;
}
+ (BOOL)setTaskSwitcherPresentation:(NSInteger)presentation error:(NSError **)error {
    if(presentation!=0&&presentation!=1) return Fail(error,@"未知的任务切换呈现方式。");
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return Fail(error,@"请在 LC 主界面选择任务切换呈现方式。");
    [[LCOrbitStorage preferences] setInteger:presentation forKey:SwitcherPresentationKey];
    NSError *writeError=[LCOrbitStorage lastError];
    if(writeError) { if(error) *error=writeError;return NO; }
    DismissTaskOverview();
    if([self respondsToSelector:@selector(refreshPresentation)]) [self refreshPresentation];
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
    return YES;
}
+ (BOOL)usesSystemMenu {
    id mode=[[LCOrbitStorage preferences] objectForKey:SwitcherModeKey];
    return mode?[mode integerValue]==0:[[LCOrbitStorage preferences] boolForKey:SystemMenuKey];
}
+ (BOOL)shouldShowFloatingMenu {
    id module=[[LCOrbitStorage preferences] objectForKey:@"LCOrbit.module.FloatingMenu.enabled"];
    return (!module || [module boolValue]) && !([self isEnabled] && [self usesSystemMenu]);
}
+ (BOOL)setUseSystemMenu:(BOOL)system error:(NSError **)error {
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return Fail(error,@"请在 LC 主界面选择多任务菜单。");
    if(PendingLaunch) return Fail(error,@"应用正在启动，请稍后再选择多任务模式。");
    [[LCOrbitStorage preferences] setInteger:system?0:1 forKey:SwitcherModeKey];
    NSError *writeError=[LCOrbitStorage lastError];
    if(writeError) { if(error) *error=writeError;return NO; }
    DismissTaskOverview();
    if([self respondsToSelector:@selector(refreshPresentation)]) [self refreshPresentation];
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
    RefreshAutomaticPiP();
    return YES;
}
+ (BOOL)setUseAdaptiveSwitcher:(BOOL)enabled error:(NSError **)error {
    if(!enabled) return [self setUseSystemMenu:NO error:error];
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return Fail(error,@"请在 LC 主界面选择多任务菜单。");
    if(PendingLaunch) return Fail(error,@"应用正在启动，请稍后再选择多任务模式。");
    [[LCOrbitStorage preferences] setInteger:2 forKey:SwitcherModeKey];
    NSError *writeError=[LCOrbitStorage lastError];
    if(writeError) { if(error) *error=writeError;return NO; }
    DismissTaskOverview();
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
    if([self respondsToSelector:@selector(refreshPresentation)]) [self refreshPresentation];
    RefreshAutomaticPiP();
    return YES;
}
+ (BOOL)setEnabled:(BOOL)enabled error:(NSError **)error {
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return Fail(error,@"请在 LC 主界面调整全屏多任务。");
    if(PendingLaunch) return Fail(error,@"应用正在启动，请稍后再调整多任务模式。");
    DismissTaskOverview();
    LCOrbitPreferences *defaults=[LCOrbitStorage preferences];
    if(enabled) {
        if(!SharedDefaults() || ![self respondsToSelector:@selector(installHooksWithError:)])
            return Fail(error,@"当前 LC 未提供可用的多任务接口。");
        if(![self installHooksWithError:error]) return NO;
        [defaults setBool:YES forKey:EnabledKey];
        NSError *writeError=[LCOrbitStorage lastError];
        if(writeError) { if(error) *error=writeError;return NO; }
    } else {
        [defaults setBool:NO forKey:EnabledKey];
        NSError *writeError=[LCOrbitStorage lastError];
        if(writeError) { if(error) *error=writeError;return NO; }
        // Restore window presentation without changing user-owned LC preferences.
        if([self respondsToSelector:@selector(refreshPresentation)]) [self refreshPresentation];
    }
    // Old releases forced LC's backend and saved a snapshot. Its provenance is
    // ambiguous after manual edits; never replay it over the user's current value.
    [[LCOrbitHost hostDefaults] removeObjectForKey:PreviousModeKey];
    if(enabled && [self respondsToSelector:@selector(refreshPresentation)]) [self refreshPresentation];
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
    RefreshAutomaticPiP();
    return YES;
}
+ (BOOL)automaticPiPEnabledForGuest:(NSDictionary *)guest {
    NSString *identity=AutomaticPiPIdentity(guest);
    id apps=[[LCOrbitStorage preferences] objectForKey:AutoPiPKey];
    return identity && [apps isKindOfClass:NSArray.class] && [apps containsObject:identity];
}
+ (BOOL)setAutomaticPiPEnabled:(BOOL)enabled forGuest:(NSDictionary *)guest error:(NSError **)error {
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return Fail(error,@"请在 LC 应用管理中设置自动画中画。");
    NSString *identity=AutomaticPiPIdentity(guest);
    if(!identity) return Fail(error,@"该项目不是可设置的 App。");
    id stored=[[LCOrbitStorage preferences] objectForKey:AutoPiPKey];
    NSMutableArray *apps=[stored isKindOfClass:NSArray.class]?[stored mutableCopy]:[NSMutableArray array];
    [apps removeObject:identity];
    if(enabled) [apps addObject:identity];
    [[LCOrbitStorage preferences] setObject:apps forKey:AutoPiPKey];
    NSError *writeError=[LCOrbitStorage lastError];
    if(writeError) { if(error) *error=writeError;return NO; }
    RefreshAutomaticPiP();
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
    return YES;
}
+ (NSDictionary *)activeGuestForAutomaticPiP {
    if(!NSThread.isMainThread || ![self isEnabled]) return nil;
    id window=[self activeWindow],scene=Call(window,@"appSceneVC");
    SEL running=NSSelectorFromString(@"isAppRunning");
    if(![scene respondsToSelector:running] || !((BOOL(*)(id,SEL))objc_msgSend)(scene,running)) return nil;
    NSArray *inventory=Call(NSClassFromString(@"LCOrbitGuestService"),@"installedApps");
    for(LCOrbitTaskWindow *entry in TaskWindows) if(entry.window==window && entry.folder.length) {
        for(NSDictionary *guest in inventory) {
            if(AutomaticPiPIdentity(guest) && [entry.bundle isEqual:guest[@"path"]] &&
               [entry.folder isEqual:CanonicalFolder(guest[@"folder"])]) {
                // Settings belong to the App; the selected live window may use
                // a different container from the inventory's configured default.
                NSMutableDictionary *active=[guest mutableCopy];
                active[@"uuid"]=entry.container;
                return active;
            }
        }
    }
    return nil;
}
+ (NSArray *)windows {
    NSMutableArray *windows=[NSMutableArray array];
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        id window=entry.window;
        if(window) [windows addObject:window]; else [TaskWindows removeObject:entry];
    }
    return windows;
}
// installedApps rescans both app roots and parses two plists per
// installed app. runningTasks is called once per second by the card
// page validator and once per app by kill-all (via closeTask), so
// reuse the inventory briefly. Only the inventory is cached: task
// windows, closing flags and native tasks are re-read every call,
// and recording a genuinely new/changed window invalidates it, so
// a just-launched app is never missed. Install/uninstall/title
// changes surface within the TTL.
static NSArray<NSDictionary *> *CachedInventory;
static NSTimeInterval CachedInventoryAt;
static void InvalidateInventoryCache(void) {
    CachedInventory=nil;CachedInventoryAt=0;
}
+ (NSArray<NSDictionary *> *)runningTasks {
    if(!NSThread.isMainThread || ![self isEnabled]) return @[];
    NSTimeInterval now=[NSDate timeIntervalSinceReferenceDate];
    if(!CachedInventory || now-CachedInventoryAt>2.0) {
        CachedInventory=Call(NSClassFromString(@"LCOrbitGuestService"),@"installedApps")?:@[];
        CachedInventoryAt=now;
    }
    return [self runningTasksForApps:CachedInventory];
}
+ (NSArray<NSDictionary *> *)runningTasksForApps:(NSArray<NSDictionary *> *)inventory {
    if(!NSThread.isMainThread || ![self isEnabled]) return @[];
    // Index the inventory once by path+canonical folder (first match
    // wins, as the old nested loops did). The nested form re-ran
    // symlink resolution for every entry/native x installed-app pair
    // on every call, including the card page's per-second check.
    NSMutableDictionary<NSString *,NSDictionary *> *byIdentity=[NSMutableDictionary dictionary];
    for(NSDictionary *guest in inventory) {
        if(![guest isKindOfClass:NSDictionary.class] || [guest[@"builtin"] boolValue]) continue;
        NSString *path=guest[@"path"],*folder=CanonicalFolder(guest[@"folder"]);
        if(![path isKindOfClass:NSString.class] || !folder.length) continue;
        NSString *key=[path stringByAppendingFormat:@"\n%@",folder];
        if(!byIdentity[key]) byIdentity[key]=guest;
    }
    NSMutableArray *tasks=[NSMutableArray array];
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        id window=entry.window,scene=Call(window,@"appSceneVC");
        SEL running=NSSelectorFromString(@"isAppRunning");
        if(entry.closing || !window || ![scene respondsToSelector:running] || !((BOOL(*)(id,SEL))objc_msgSend)(scene,running)) continue;
        if(!entry.bundle.length || !entry.folder.length) continue;
        NSDictionary *guest=byIdentity[[entry.bundle stringByAppendingFormat:@"\n%@",entry.folder]];
        if(!guest) continue;
        NSMutableDictionary *task=[guest mutableCopy];
        task[@"uuid"]=entry.container;task[@"window"]=window;task[@"token"]=entry.token;
        task[@"active"]=@(window==ActiveWindow);task[@"native"]=@NO;task[@"lastActivated"]=@(entry.lastActivated);
        [tasks addObject:task];
    }
    id nativeTasks=Call(NativeManager(),@"orbitRunningTasks");
    if([nativeTasks isKindOfClass:NSArray.class]) for(NSDictionary *native in nativeTasks) {
        if(![native isKindOfClass:NSDictionary.class] || ![native[@"token"] isKindOfClass:NSString.class]) continue;
        if(!TaskPathComponent(native[@"container"])) continue;
        NSString *bundle=native[@"bundle"],*folder=CanonicalFolder(native[@"folder"]);
        if(![bundle isKindOfClass:NSString.class] || !folder.length) continue;
        NSDictionary *guest=byIdentity[[bundle stringByAppendingFormat:@"\n%@",folder]];
        if(!guest) continue;
        NSMutableDictionary *task=[guest mutableCopy];
        task[@"uuid"]=native[@"container"];
        if(!MatchingNativeTask(task,native)) continue;
        task[@"native"]=@YES;task[@"active"]=@([native[@"active"] boolValue]);task[@"token"]=native[@"token"];
        if([native[@"sceneIdentifier"] isKindOfClass:NSString.class]) task[@"sceneIdentifier"]=native[@"sceneIdentifier"];
        [tasks addObject:task];
    }
    return tasks;
}
+ (NSDictionary *)currentTaskMatchingHandle:(NSDictionary *)handle {
    if(![handle isKindOfClass:NSDictionary.class] || ![handle[@"token"] isKindOfClass:NSString.class]) return nil;
    for(NSDictionary *task in [self runningTasks]) {
        if([task[@"token"] isEqual:handle[@"token"]] && [task[@"path"] isEqual:handle[@"path"]] &&
           [task[@"uuid"] isEqual:handle[@"uuid"]] && [CanonicalFolder(task[@"folder"]) isEqual:CanonicalFolder(handle[@"folder"])] &&
           [task[@"native"] isEqual:handle[@"native"]] && task[@"window"]==handle[@"window"]) return task;
    }
    return nil;
}
+ (BOOL)activateTask:(NSDictionary *)handle error:(NSError **)error {
    NSDictionary *task=[self currentTaskMatchingHandle:handle];
    if(!task) return Fail(error,@"这个任务已退出或重新启动，请重新打开任务切换。");
    // Preflight before dismissing: dismissing first and then failing
    // restored every guest to its hidden state over a grey host.
    if([task[@"native"] boolValue]) {
        Class manager=NativeManager();SEL activate=NSSelectorFromString(@"orbitActivateTaskWithBundleId:dataUUID:");
        if(![manager respondsToSelector:activate]) return Fail(error,@"应用窗口暂不可激活，请稍后重试。");
        if(((BOOL(*)(id,SEL,id,id))objc_msgSend)(manager,activate,task[@"path"],task[@"uuid"])) {
            DismissTaskOverview();
            PostGuestVideoSignal(task[@"path"],task[@"uuid"],YES);
            return YES;
        }
        DismissTaskOverview();
        [self showHome];
        return Fail(error,@"应用窗口暂不可激活，请稍后重试。");
    }
    id window=task[@"window"];SEL activate=NSSelectorFromString(@"orbit_activate");
    if(![window respondsToSelector:activate]) return Fail(error,@"应用窗口暂不可激活，请稍后重试。");
    // Activate UNDER the expanded poster cover, then dismiss:
    // dismissing first restored the previous guest visible
    // fullscreen for a frame (switch flicker, video evidence).
    ((void(*)(id,SEL))objc_msgSend)(window,activate);
    DismissTaskOverviewForActivating(window);
    // didActivateWindow may not fire when this guest was already the
    // tracked active window (returning from the deck to the same
    // video app): grant foreground/resume explicitly so auto-paused
    // video always resumes on selection.
    PostGuestVideoSignal(task[@"path"],task[@"uuid"],YES);
    return YES;
}
+ (BOOL)closeTask:(NSDictionary *)handle error:(NSError **)error {
    NSDictionary *task=[self currentTaskMatchingHandle:handle];
    return task?[self closeGuest:task error:error]:Fail(error,@"这个任务已退出或重新启动，没有关闭其他任务。");
}
+ (BOOL)closeTaskFromOverview:(NSDictionary *)handle error:(NSError **)error {
    NSDictionary *task=[self currentTaskMatchingHandle:handle];
    if(!task || [task[@"native"] boolValue]) return Fail(error,@"这个任务已退出或发生变化。");
    return [self closeGuest:task dismissOverview:NO error:error];
}
+ (id)activeWindow { return [self isEnabled]?ActiveWindow:nil; }
+ (void)recordWindow:(id)window bundle:(NSString *)bundle container:(NSString *)container {
    if(!window || !TaskPathComponent(bundle) || !TaskPathComponent(container)) return;
    if(!TaskWindows) TaskWindows=[NSMutableArray array];
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        if(!entry.window) [TaskWindows removeObject:entry];
        else if(entry.window==window) {
            if([entry.bundle isEqual:bundle]&&[entry.container isEqual:container]) {
                // folder may have failed to resolve on first record
                // (PendingGuest mismatch / bundle lookup empty); a
                // nil folder permanently hid the task from cards
                // and kill-all. Retry resolution on re-record.
                if(!entry.folder) {
                    if([PendingGuest[@"path"] isEqual:bundle] && [PendingGuest[@"uuid"] isEqual:container])
                        entry.folder=CanonicalFolder(PendingGuest[@"folder"]);
                    if(!entry.folder) {
                        Class utils=NSClassFromString(@"LCSharedUtils");
                        SEL find=NSSelectorFromString(@"findBundleWithBundleId:isSharedAppOut:");
                        if([utils respondsToSelector:find]) {
                            bool shared=false;
                            NSBundle *bundleInfo=((id(*)(id,SEL,id,bool*))objc_msgSend)(utils,find,bundle,&shared);
                            entry.folder=CanonicalFolder(bundleInfo.bundlePath);
                        }
                    }
                    if(entry.folder) InvalidateInventoryCache();
                }
                return;
            }
            // Decorated VC reused for another guest: stale identity
            // made the task vanish from / mismatch in the deck.
            entry.bundle=bundle;entry.container=container;entry.folder=nil;
            entry.closing=NO;entry.token=NSUUID.UUID.UUIDString;
            if([PendingGuest[@"path"] isEqual:bundle] && [PendingGuest[@"uuid"] isEqual:container])
                entry.folder=CanonicalFolder(PendingGuest[@"folder"]);
            if(!entry.folder) {
                Class utils=NSClassFromString(@"LCSharedUtils");
                SEL find=NSSelectorFromString(@"findBundleWithBundleId:isSharedAppOut:");
                if([utils respondsToSelector:find]) {
                    bool shared=false;
                    NSBundle *bundleInfo=((id(*)(id,SEL,id,bool*))objc_msgSend)(utils,find,bundle,&shared);
                    entry.folder=CanonicalFolder(bundleInfo.bundlePath);
                }
            }
            InvalidateInventoryCache();
            return;
        }
    }
    LCOrbitTaskWindow *entry=[LCOrbitTaskWindow new];entry.window=window;entry.token=NSUUID.UUID.UUIDString;
    if([PendingGuest[@"path"] isEqual:bundle] && [PendingGuest[@"uuid"] isEqual:container])
        entry.folder=CanonicalFolder(PendingGuest[@"folder"]);
    if(!entry.folder) {
        Class utils=NSClassFromString(@"LCSharedUtils");
        SEL find=NSSelectorFromString(@"findBundleWithBundleId:isSharedAppOut:");
        if([utils respondsToSelector:find]) {
            bool shared=false;
            NSBundle *bundleInfo=((id(*)(id,SEL,id,bool*))objc_msgSend)(utils,find,bundle,&shared);
            entry.folder=CanonicalFolder(bundleInfo.bundlePath);
        }
    }
    entry.bundle=bundle;entry.container=container;[TaskWindows addObject:entry];
    // A new task may be a just-installed app missing from the
    // cached inventory. Re-recording an unchanged window (the
    // refreshPresentation scan) deliberately does not invalidate.
    InvalidateInventoryCache();
}
+ (void)forgetWindow:(id)window {
    BOOL changed=NO;
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        if(!entry.window || entry.window==window) {
            [TaskWindows removeObject:entry];
            changed=YES;
        }
    }
    if(ActiveWindow==window) { ActiveWindow=nil;changed=YES; }
    // Module shutdown calls forgetWindow:nil even if no weak entry expired.
    // Reconcile the auto-PiP opt-in immediately in that case as well.
    RefreshAutomaticPiP();
    if(changed) {
        // Scene cleanup may still be running. Redraw after LC finishes it.
        dispatch_async(dispatch_get_main_queue(), ^{
            NSDictionary *info=window?@{@"exitedWindow":window}:nil;
            [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification
                object:self userInfo:info];
        });
    }
}
+ (void)didActivateWindow:(id)window {
    if(!window) return;
    id previousWindow=ActiveWindow;
    if([self isManagingWindows]) for(id other in [self windows]) if(other!=window) SetVisible(other,NO);
    ActiveWindow=window;
    for(LCOrbitTaskWindow *entry in TaskWindows)
        if(entry.window==window)entry.lastActivated=[NSDate timeIntervalSinceReferenceDate];
    RefreshAutomaticPiP();
    // Switching straight to another guest leaves the previous one
    // in the background exactly like going home: pause its video.
    // Returning to the auto-paused guest resumes only that media.
    if(previousWindow && previousWindow!=window)
        [self pauseVideoMediaForReturnHomeFromWindow:previousWindow bundle:nil];
    // Multi-guest arbitration: whichever guest is switched to plays
    // exclusively; every other guest (video or music, custom engine
    // or AVPlayer) pauses and yields its session. Scoped signals go
    // only to non-active guests, so the foreground guest is never
    // touched. Going home activates nobody, so lone background
    // music keeps playing (first-leave behaviour unchanged).
    // Priority order: everyone else yields FIRST (pause + session
    // deactivation), the selected guest is granted LAST below, so
    // its session activation/resume is the final word instead of
    // being knocked out by a later deactivation landing after it.
    LCOrbitTaskWindow *activeEntry=EntryForWindow(window);
    for(LCOrbitTaskWindow *entry in TaskWindows)
        if(entry!=activeEntry && entry.window!=window)
            PostGuestAudioPauseSignal(entry.bundle,entry.container);
    if([self isEnabled] && [self usesNativeTaskWindows])
        for(NSDictionary *task in [self runningTasks])
            // Native active flag can be stale at selection time;
            // never arbitrate the guest just activated.
            if(![task[@"active"] boolValue] &&
               !(activeEntry && [task[@"path"] isEqual:activeEntry.bundle] &&
                 [task[@"uuid"] isEqual:activeEntry.container]))
                PostGuestAudioPauseSignal(task[@"path"],task[@"uuid"]);
    // Grant last (see priority order above).
    [self resumeAutoPausedVideoMediaForWindow:window];
    if([self isEnabled]) [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskMenuRequestedNotification
        object:self userInfo:@{@"expanded":@NO}];
}
+ (void)didHideWindow:(id)window {
    if(!window||ActiveWindow!=window) return;
    ActiveWindow=nil;
    RefreshAutomaticPiP();
    // Native minimize/home path: same backgrounding as showHome.
    [self pauseVideoMediaForReturnHomeFromWindow:window bundle:nil];
    if([self isEnabled]) [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskMenuRequestedNotification
        object:self userInfo:@{@"expanded":@NO}];
}
+ (void)requestMenu {
    if(!NSThread.isMainThread || ![self isEnabled] || [self usesSystemMenu]) return;
    [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskMenuRequestedNotification
        object:self userInfo:@{@"expanded":@YES}];
}
+ (BOOL)isCurrentGuest:(NSDictionary *)guest {
    if(![self isEnabled] || [guest[@"builtin"] boolValue]) return NO;
    NSDictionary *native=NativeTask(guest);
    if(MatchingNativeTask(guest,native)) return [native[@"active"] boolValue];
    for(LCOrbitTaskWindow *entry in TaskWindows)
        if(entry.window && entry.window==ActiveWindow && [entry.bundle isEqual:guest[@"path"]] &&
           [entry.container isEqual:guest[@"uuid"]] && [entry.folder isEqual:CanonicalFolder(guest[@"folder"])]) return YES;
    return NO;
}
// Use LC's own PiPManager rather than creating another AVKit controller.
// Only explicit user taps request PiP; switching apps never starts it silently.
+ (BOOL)togglePiPForActiveWindow:(NSError **)error {
    if(!NSThread.isMainThread || ![self isEnabled] || ![LCOrbitHost isHostUI])
        return Fail(error,@"请在 LC 多任务界面使用画中画。");
    if(@available(iOS 16.0,*)) {} else return Fail(error,@"此系统不支持 LC 画中画。");
    id window=[self activeWindow];
    id scene=Call(window,@"appSceneVC");
    SEL running=NSSelectorFromString(@"isAppRunning");
    if(!window || ![scene respondsToSelector:running] ||
       !((BOOL(*)(id,SEL))objc_msgSend)(scene,running))
        return Fail(error,@"没有正在播放的前台任务，请先打开目标 App。");
    Class manager=NSClassFromString(@"PiPManager");
    id pip=Call(manager,@"shared");
    SEL inspect=NSSelectorFromString(@"isPiPWithDecoratedVC:");
    SEL begin=NSSelectorFromString(@"startPiPWithVC:");
    SEL stop=NSSelectorFromString(@"stopPiP");
    if(!pip || ![pip respondsToSelector:inspect] ||
       ![pip respondsToSelector:begin] || ![pip respondsToSelector:stop])
        return Fail(error,@"当前 LC 未提供兼容的画中画管理器。");
    DismissTaskOverview();
    if(((BOOL(*)(id,SEL,id))objc_msgSend)(pip,inspect,window))
        ((void(*)(id,SEL))objc_msgSend)(pip,stop);
    else ((void(*)(id,SEL,id))objc_msgSend)(pip,begin,scene);
    return YES;
}
+ (BOOL)isPiPActive {
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI]) return NO;
    id manager=Call(NSClassFromString(@"PiPManager"),@"shared");
    SEL active=NSSelectorFromString(@"isPiP");
    return [manager respondsToSelector:active] &&
        ((BOOL(*)(id,SEL))objc_msgSend)(manager,active);
}
+ (BOOL)stopPiPIfActive:(NSError **)error {
    if(!NSThread.isMainThread || ![LCOrbitHost isHostUI])
        return Fail(error,@"请从 LC 主界面关闭画中画。");
    id manager=Call(NSClassFromString(@"PiPManager"),@"shared");
    SEL stop=NSSelectorFromString(@"stopPiP");
    if(!manager || ![manager respondsToSelector:stop])
        return Fail(error,@"当前 LC 未提供画中画关闭接口。");
    if(![self isPiPActive]) return Fail(error,@"画中画已经关闭。");
    ((void(*)(id,SEL))objc_msgSend)(manager,stop);
    return YES;
}
+ (void)showHome {
    // Never early-return on disabled config: the deck may still be
    // up and guests still covering the host (exit回不到宿主).
    if(!NSThread.isMainThread){dispatch_async(dispatch_get_main_queue(),^{[self showHome];});return;}
    // Pause positively-identified video before hiding guests;
    // hiding alone never interrupts the guest's playback. Native
    // task windows keep no ActiveWindow, so resolve the active
    // guest's bundle from the task list for classification.
    id leavingWindow=ActiveWindow;
    NSString *leavingBundle=nil;
    LCOrbitTaskWindow *leavingEntry=EntryForWindow(leavingWindow);
    if(leavingEntry) leavingBundle=leavingEntry.bundle;
    if([self isEnabled] && [self usesNativeTaskWindows]) {
        for(NSDictionary *task in [self runningTasks])
            if([task[@"active"] boolValue]) {
                // Native windows have no entry: signal by identity.
                if(![self isPiPActive])
                    PostGuestVideoSignal(task[@"path"],task[@"uuid"],NO);
                leavingBundle=task[@"path"];
                break;
            }
    }
    // Signal before hiding/backgrounding so the guest can pause while
    // its main runloop is still foreground. Every running guest gets
    // the background signal, not only the tracked active one: a stale
    // ActiveWindow must not leave a sounding guest behind. Guests
    // already paused/manual/music are unaffected guest-side.
    if(![self isPiPActive]) {
        for(LCOrbitTaskWindow *entry in [TaskWindows copy])
            if(entry.window) PostGuestVideoSignal(entry.bundle,entry.container,NO);
    }
    (void)leavingBundle;
    DismissTaskOverview();
    if([self isEnabled]&&[self usesNativeTaskWindows]) {
        Class manager=NativeManager();SEL home=NSSelectorFromString(@"orbitShowHome");
        if([manager respondsToSelector:home]) ((BOOL(*)(id,SEL))objc_msgSend)(manager,home);
    }
    // Hide AND background every guest scene (SetVisible sends
    // setForeground:NO): video resign-pauses and resumes on return,
    // music keeps background playback. The keep-foreground orb
    // experiment is reverted -- it did not stop first-leave music
    // pause and left video sounding on the host page.
    for(id window in [self windows]) SetVisible(window,NO);
    ActiveWindow=nil;
    RefreshAutomaticPiP();
    // Re-sync host presentation after going home: restores any
    // provisionally hidden host surface and re-lays-out guests, so
    // exit cannot land on a blank grey host page. ActiveWindow is
    // already nil, so this does not re-foreground a guest.
    if([self isEnabled]&&[self respondsToSelector:@selector(refreshPresentation)])
        dispatch_async(dispatch_get_main_queue(),^{[self refreshPresentation];});
}
+ (BOOL)isRunningGuest:(NSDictionary *)guest {
    if(!NSThread.isMainThread || ![self isEnabled] || ![guest isKindOfClass:NSDictionary.class] ||
       !TaskPathComponent(guest[@"path"]) || !TaskPathComponent(guest[@"uuid"])) return NO;
    NSString *folder=CanonicalFolder(guest[@"folder"]);
    if(!folder.length) return NO;
    if(MatchingNativeTask(guest,NativeTask(guest))) return YES;
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        id window=entry.window;
        if(!window || ![entry.bundle isEqual:guest[@"path"]] ||
           ![entry.container isEqual:guest[@"uuid"]] || ![entry.folder isEqual:folder]) continue;
        id scene=Call(window,@"appSceneVC");
        SEL isRunning=NSSelectorFromString(@"isAppRunning");
        if([scene respondsToSelector:isRunning] &&
           ((BOOL(*)(id,SEL))objc_msgSend)(scene,isRunning) &&
           [window respondsToSelector:NSSelectorFromString(@"closeWindow")]) return YES;
    }
    return NO;
}
+ (BOOL)closeGuest:(NSDictionary *)guest error:(NSError **)error {
    return [self closeGuest:guest dismissOverview:YES error:error];
}
+ (BOOL)closeGuest:(NSDictionary *)guest dismissOverview:(BOOL)dismissOverview error:(NSError **)error {
    if(![self isRunningGuest:guest]) return Fail(error,@"目标任务未运行或身份已变化，未关闭其他任务。");
    if(MatchingNativeTask(guest,NativeTask(guest))) {
        Class manager=NativeManager();SEL close=NSSelectorFromString(@"orbitCloseTaskWithBundleId:dataUUID:");
        if(![manager respondsToSelector:close]) return Fail(error,@"系统窗口已经退出或暂不可关闭。");
        if(dismissOverview) DismissTaskOverview();
        if(((BOOL(*)(id,SEL,id,id))objc_msgSend)(manager,close,guest[@"path"],guest[@"uuid"])) {
            InvalidateInventoryCache();
            dispatch_async(dispatch_get_main_queue(),^{
                [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
            });
            return YES;
        }
        return Fail(error,@"系统窗口已经退出或暂不可关闭。");
    }
    NSString *folder=CanonicalFolder(guest[@"folder"]);
    // Preflight closing/running before dismissing the deck.
    BOOL closable=NO;
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        id window=entry.window;
        if(!window || ![entry.bundle isEqual:guest[@"path"]] ||
           ![entry.container isEqual:guest[@"uuid"]] || ![entry.folder isEqual:folder]) continue;
        if(entry.closing) return Fail(error,@"应用正在关闭，请稍后重试。");
        id scene=Call(window,@"appSceneVC");
        SEL isRunning=NSSelectorFromString(@"isAppRunning"), close=NSSelectorFromString(@"closeWindow");
        if([scene respondsToSelector:isRunning] &&
           ((BOOL(*)(id,SEL))objc_msgSend)(scene,isRunning) &&
           [window respondsToSelector:close]) closable=YES;
    }
    if(!closable) return Fail(error,@"目标任务已退出，未执行关闭操作。");
    if(dismissOverview) DismissTaskOverview();
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        id window=entry.window;
        if(!window || ![entry.bundle isEqual:guest[@"path"]] ||
           ![entry.container isEqual:guest[@"uuid"]] || ![entry.folder isEqual:folder]) continue;
        // Never substitute the active task if this target has already exited.
        id scene=Call(window,@"appSceneVC");
        SEL isRunning=NSSelectorFromString(@"isAppRunning"), close=NSSelectorFromString(@"closeWindow");
        if(entry.closing) return Fail(error,@"应用正在关闭，请稍后重试。");
        if(![scene respondsToSelector:isRunning] ||
           !((BOOL(*)(id,SEL))objc_msgSend)(scene,isRunning) ||
           ![window respondsToSelector:close]) break;
        entry.closing=YES;
        ScheduleClosingReset(entry);
        ((void(*)(id,SEL))objc_msgSend)(window,close);
        // Data refresh must not lag the close: drop the cached
        // inventory and notify listeners (grid running-dot, deck)
        // immediately instead of waiting out the cache TTL.
        InvalidateInventoryCache();
        if(dismissOverview) dispatch_async(dispatch_get_main_queue(),^{
            [NSNotificationCenter.defaultCenter postNotificationName:LCOrbitMultitaskConfigurationChangedNotification object:self];
        });
        return YES;
    }
    return Fail(error,@"目标任务已退出，未执行关闭操作。");
}
+ (BOOL)closeCurrentGuest {
    id window=[self activeWindow];SEL close=NSSelectorFromString(@"closeWindow");
    if(!window || ![window respondsToSelector:close]) return NO;
    DismissTaskOverview();
    for(LCOrbitTaskWindow *entry in TaskWindows) if(entry.window==window) {
        entry.closing=YES;ScheduleClosingReset(entry);break;
    }
    ((void(*)(id,SEL))objc_msgSend)(window,close);
    return YES;
}
+ (BOOL)launchGuest:(NSDictionary *)guest error:(NSError **)error {
    if(!NSThread.isMainThread || ![self isEnabled]) return Fail(error,@"全屏多任务仅在已启用的 LC 宿主中可用。");
    if(![guest isKindOfClass:NSDictionary.class] || !TaskPathComponent(guest[@"path"]) ||
       !TaskPathComponent(guest[@"uuid"]) || !CanonicalFolder(guest[@"folder"]) ||
       ![guest[@"launchable"] boolValue] || [guest[@"builtin"] boolValue])
        return Fail(error,@"应用暂不可多任务启动，请先从 LC 启动。");
    if(PendingLaunch) return Fail(error,@"另一个应用正在启动，请稍后再试。");
    DismissTaskOverview();
    NSDictionary *native=NativeTask(guest);
    if(native) {
        if(!MatchingNativeTask(guest,native)) return Fail(error,@"系统任务尚未就绪或应用作用域已变化，请稍后重试。");
        Class manager=NativeManager();SEL activate=NSSelectorFromString(@"orbitActivateTaskWithBundleId:dataUUID:");
        if([manager respondsToSelector:activate] && ((BOOL(*)(id,SEL,id,id))objc_msgSend)(manager,activate,guest[@"path"],guest[@"uuid"])) return YES;
        return Fail(error,@"系统窗口暂不可激活，请从系统多任务切回。");
    }
    if(![self usesAdaptiveSwitcher] && ![self usesSystemMenu] && [SharedDefaults() integerForKey:@"LCMultitaskMode"]!=0)
        return Fail(error,@"微珠全屏多任务需要虚拟窗口，请在 LC 多任务设置中选择虚拟窗口；系统模式保留 LC 当前设置。");
    for(LCOrbitTaskWindow *entry in [TaskWindows copy]) {
        if(!entry.window || ![entry.bundle isEqual:guest[@"path"]] || ![entry.container isEqual:guest[@"uuid"]]) continue;
        if(![entry.folder isEqual:CanonicalFolder(guest[@"folder"])])
            return Fail(error,@"同名容器已有其他作用域的任务，请从 LC 原入口处理。");
        if(entry.closing) return Fail(error,@"应用正在关闭，请稍后重试。");
        id scene=Call(entry.window,@"appSceneVC");
        SEL running=NSSelectorFromString(@"isAppRunning"), activate=NSSelectorFromString(@"orbit_activate");
        if(![scene respondsToSelector:running] || !((BOOL(*)(id,SEL))objc_msgSend)(scene,running) ||
           ![entry.window respondsToSelector:activate]) return Fail(error,@"应用窗口尚未就绪，请稍后再试。");
        ((void(*)(id,SEL))objc_msgSend)(entry.window,activate);
        return YES;
    }
    Class sharedUtils=NSClassFromString(@"LCSharedUtils");
    SEL owner=NSSelectorFromString(@"getContainerUsingLCSchemeWithFolderName:");
    if(![sharedUtils respondsToSelector:owner]) return Fail(error,@"当前 LC 无法检查容器占用状态，请使用 LC 原入口启动。");
    if([((id(*)(id,SEL,id))objc_msgSend)(sharedUtils,owner,guest[@"uuid"]) length])
        return Fail(error,@"此容器已在其他 LC 或任务中运行，请从 LC 原入口切回。");
    Class utils=NSClassFromString(@"LCUtils");
    SEL launch=NSSelectorFromString(@"launchMultitaskGuestApp:completionHandler:");
    if(![utils respondsToSelector:launch] || ![Call(utils,@"liveProcessBundleIdentifier") length])
        return Fail(error,@"未找到 LC 多任务启动接口或 LiveProcess 扩展，请检查 LC 安装。");
    if([self usesNativeTaskWindows]) {
        Class manager=NativeManager();SEL open=NSSelectorFromString(@"orbitOpenAppWindowWithDisplayName:bundleId:dataUUID:completionHandler:");
        if(![manager respondsToSelector:open]) return Fail(error,@"请更新 LC 宿主以使用系统任务窗口。");
        SEL resolve=NSSelectorFromString(@"findBundleWithBundleId:isSharedAppOut:");
        bool shared=false;
        id resolved=[sharedUtils respondsToSelector:resolve]?
            ((id(*)(id,SEL,id,bool*))objc_msgSend)(sharedUtils,resolve,guest[@"path"],&shared):nil;
        if(![CanonicalFolder(Call(resolved,@"bundlePath")) isEqual:CanonicalFolder(guest[@"folder"])])
            return Fail(error,@"目标 App 的作用域与 LC 解析结果不一致，未启动其他同名应用。");
        NSUUID *token=NSUUID.UUID;PendingLaunch=token;PendingGuest=[guest copy];
        void (^completion)(NSNumber *,NSError *)=^(NSNumber *pid,NSError *failure) {
            if(NSThread.isMainThread) FinishLaunch(token,pid,failure);
            else dispatch_async(dispatch_get_main_queue(),^{FinishLaunch(token,pid,failure);});
        };
        ((void(*)(id,SEL,id,id,id,id))objc_msgSend)(manager,open,guest[@"title"]?:guest[@"path"],guest[@"path"],guest[@"uuid"],completion);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
            if(PendingLaunch==token) { NSError *timeout=nil;Fail(&timeout,@"系统窗口启动超时，请从 LC 检查应用状态。");FinishLaunch(token,nil,timeout); }
        });
        return YES;
    }
    NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
    if([defaults objectForKey:@"selected"] || [defaults objectForKey:@"selectedContainer"])
        return Fail(error,@"LC 中已有待处理的启动请求，请稍后再试。");
    [defaults setBool:NO forKey:@"LCOpenSideStore"];
    [defaults removeObjectForKey:@"launchAppUrlScheme"];
    [defaults setObject:guest[@"path"] forKey:@"selected"];
    [defaults setObject:guest[@"uuid"] forKey:@"selectedContainer"];
    NSUUID *token=NSUUID.UUID;PendingLaunch=token;PendingGuest=[guest copy];
    void (^completion)(NSNumber *,NSError *)=^(NSNumber *pid,NSError *failure) {
        if(NSThread.isMainThread) FinishLaunch(token,pid,failure);
        else dispatch_async(dispatch_get_main_queue(),^{FinishLaunch(token,pid,failure);});
    };
    ((void(*)(id,SEL,id,id))objc_msgSend)(utils,launch,guest[@"title"]?:guest[@"path"],completion);
    // LCUtils consumes both keys synchronously. Do not leave restart selections on error.
    if([[defaults stringForKey:@"selected"] isEqual:guest[@"path"]] &&
       [[defaults stringForKey:@"selectedContainer"] isEqual:guest[@"uuid"]]) {
        [defaults removeObjectForKey:@"selected"];[defaults removeObjectForKey:@"selectedContainer"];
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if(PendingLaunch==token) {
            NSError *timeout=nil;Fail(&timeout,@"多任务启动超时，请从 LC 检查应用状态。");
            FinishLaunch(token,nil,timeout);
        }
    });
    return YES;
}
@end
