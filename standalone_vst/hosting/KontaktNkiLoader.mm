/*
 *  Copyright (C) 2026 Dominic Battré
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "KontaktNkiLoader.h"

#if JUCE_MAC

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Weverything")
#import <Cocoa/Cocoa.h>

@interface SVSTSyntheticDraggingInfo : NSObject <NSDraggingInfo>
@property(nonatomic, strong) NSWindow *destWindow;
@property(nonatomic, assign) NSPoint location;
@property(nonatomic, strong) NSPasteboard *pasteboard;
@property(nonatomic, strong) NSURL *fileURL;
@property(nonatomic, assign) NSDragOperation opMask;
@property(nonatomic, assign) NSInteger seqNumber;
@property(nonatomic, assign) BOOL animates;
@property(nonatomic, assign) NSDraggingFormation formation;
@property(nonatomic, assign) NSInteger validItemCount;
@end

@implementation SVSTSyntheticDraggingInfo

- (NSWindow *)draggingDestinationWindow {
  return self.destWindow;
}
- (NSDragOperation)draggingSourceOperationMask {
  return self.opMask;
}
- (NSPoint)draggingLocation {
  return self.location;
}
- (NSPoint)draggedImageLocation {
  return self.location;
}
- (NSImage *)draggedImage {
  return nil;
}
- (NSPasteboard *)draggingPasteboard {
  return self.pasteboard;
}
- (id)draggingSource {
  return nil;
}
- (NSInteger)draggingSequenceNumber {
  return self.seqNumber;
}
- (void)slideDraggedImageTo:(NSPoint)screenPoint {
  (void)screenPoint;
}

- (NSArray<NSString *> *)namesOfPromisedFilesDroppedAtDestination:
    (NSURL *)dropDestination {
  (void)dropDestination;
  return @[];
}

- (BOOL)animatesToDestination {
  return self.animates;
}
- (void)setAnimatesToDestination:(BOOL)flag {
  self.animates = flag;
}
- (NSDraggingFormation)draggingFormation {
  return self.formation;
}
- (void)setDraggingFormation:(NSDraggingFormation)fmt {
  self.formation = fmt;
}
- (NSInteger)numberOfValidItemsForDrop {
  return self.validItemCount;
}
- (void)setNumberOfValidItemsForDrop:(NSInteger)count {
  self.validItemCount = count;
}
- (NSSpringLoadingHighlight)springLoadingHighlight {
  return NSSpringLoadingHighlightNone;
}
- (void)resetSpringLoading {
}

- (void)
    enumerateDraggingItemsWithOptions:(NSDraggingItemEnumerationOptions)enumOpts
                              forView:(NSView *)view
                              classes:(NSArray<Class> *)classArray
                        searchOptions:
                            (NSDictionary<NSPasteboardReadingOptionKey, id> *)
                                searchOptions
                           usingBlock:(void (^)(NSDraggingItem *draggingItem,
                                                NSInteger idx,
                                                BOOL *stop))block {
  (void)enumOpts;
  (void)view;
  (void)searchOptions;

  if (block == nil || self.fileURL == nil)
    return;

  for (Class cls in classArray) {
    if (cls == [NSURL class] || [self.fileURL isKindOfClass:cls]) {
      NSDraggingItem *item =
          [[NSDraggingItem alloc] initWithPasteboardWriter:self.fileURL];
      item.draggingFrame = NSMakeRect(self.location.x, self.location.y, 16, 16);
      BOOL stop = NO;
      block(item, 0, &stop);
      break;
    }
  }
}

@end

namespace {

void collectCandidateViews(NSView *view, NSMutableArray<NSView *> *outViews) {
  if (view == nil || [view isHidden])
    return;

  // Depth-first: children first so deepest plugin subviews are tested before
  // wrappers.
  for (NSView *sub in [view subviews])
    collectCandidateViews(sub, outViews);

  [outViews addObject:view];
}

} // namespace

JUCE_END_IGNORE_WARNINGS_GCC_LIKE

namespace standalonevst {

void KontaktNkiLoader::startLoading(juce::Component *editorComponent,
                                    const juce::File &nkiFile,
                                    CompletionCallback onComplete) {
  cancel();

  targetEditor = editorComponent;
  pendingNkiFile = nkiFile;
  completionCallback = std::move(onComplete);
  attemptsRemaining = 35;

  // Give Kontakt's VST3 GUI a brief moment to attach and initialise its view
  // tree.
  startTimer(600);
}

void KontaktNkiLoader::cancel() {
  stopTimer();
  targetEditor = nullptr;
  pendingNkiFile = juce::File();
  completionCallback = nullptr;
  attemptsRemaining = 0;
}

void KontaktNkiLoader::timerCallback() {
  // Stop the timer BEFORE attempting the drop! Large Kontakt libraries (e.g.
  // Action Strings 2) open a "Progress" dialog that pumps a nested macOS run
  // loop inside performDragOperation:; if the timer stayed armed, it would
  // re-enter timerCallback() and trigger repeated drops + Progress popups.
  stopTimer();

  if (isDropping)
    return;

  if (targetEditor == nullptr || !pendingNkiFile.existsAsFile()) {
    auto cb = std::move(completionCallback);
    cancel();
    if (cb)
      cb(false, "Kontakt editor closed before NKI could be loaded.");
    return;
  }

  const juce::ScopedValueSetter<bool> dropGuard(isDropping, true);

  if (trySyntheticDrop(targetEditor.getComponent(), pendingNkiFile)) {
    auto cb = std::move(completionCallback);
    cancel();
    if (cb)
      cb(true, {});
    return;
  }

  --attemptsRemaining;
  if (attemptsRemaining <= 0) {
    auto cb = std::move(completionCallback);
    cancel();
    if (cb)
      cb(false,
         "Timed out waiting for Kontakt to accept the .nki drag-and-drop.");
    return;
  }

  startTimer(300);
}

bool KontaktNkiLoader::trySyntheticDrop(juce::Component *editorComponent,
                                        const juce::File &nkiFile) {
  if (editorComponent == nullptr || !editorComponent->isShowing())
    return false;

  auto *peer = editorComponent->getPeer();
  if (peer == nullptr)
    return false;

  JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Weverything")
  @autoreleasepool {
    NSView *rootView = (__bridge NSView *)peer->getNativeHandle();
    if (rootView == nil)
      return false;

    NSWindow *window = [rootView window];
    if (window == nil || ![window isVisible])
      return false;

    NSString *nsPath =
        [NSString stringWithUTF8String:nkiFile.getFullPathName().toRawUTF8()];
    if (nsPath == nil)
      return false;

    NSURL *fileURL = [NSURL fileURLWithPath:nsPath];
    if (fileURL == nil)
      return false;

    NSPasteboard *pb = [NSPasteboard pasteboardWithUniqueName];
    [pb clearContents];
    [pb writeObjects:@[ fileURL ]];
    [pb setPropertyList:@[ nsPath ] forType:@"NSFilenamesPboardType"];

    // Compute the editor's bounding rect in rootView coordinates so we only
    // target views inside the plugin editor (and never the top toolbar).
    const auto editorInPeer = peer->getComponent().getLocalArea(
        editorComponent, editorComponent->getLocalBounds());

    NSMutableArray<NSView *> *candidates = [NSMutableArray array];
    collectCandidateViews(rootView, candidates);

    static NSInteger sSequenceNumber = 1000;

    for (NSView *view in candidates) {
      NSString *className = NSStringFromClass([view class]);
      if ([className hasPrefix:@"JuceNSView"])
        continue;

      if (![view respondsToSelector:@selector(draggingEntered:)] ||
          ![view respondsToSelector:@selector(performDragOperation:)]) {
        continue;
      }

      const NSRect bounds = [view bounds];
      if (bounds.size.width < 10.0 || bounds.size.height < 10.0)
        continue;

      const NSPoint centerInView = NSMakePoint(NSMidX(bounds), NSMidY(bounds));
      const NSPoint centerInRoot = [view convertPoint:centerInView
                                               toView:rootView];

      // JUCE's rootView uses top-left origin if flipped, bottom-left otherwise.
      const double juceY =
          [rootView isFlipped]
              ? centerInRoot.y
              : ([rootView bounds].size.height - centerInRoot.y);
      if (!editorInPeer.contains(static_cast<int>(centerInRoot.x),
                                 static_cast<int>(juceY))) {
        continue;
      }

      const NSPoint dropPointInWindow = [view convertPoint:centerInView
                                                    toView:nil];

      SVSTSyntheticDraggingInfo *dragInfo =
          [[SVSTSyntheticDraggingInfo alloc] init];
      dragInfo.destWindow = window;
      dragInfo.location = dropPointInWindow;
      dragInfo.pasteboard = pb;
      dragInfo.fileURL = fileURL;
      dragInfo.opMask =
          NSDragOperationCopy | NSDragOperationLink | NSDragOperationGeneric;
      dragInfo.seqNumber = ++sSequenceNumber;
      dragInfo.animates = NO;
      dragInfo.formation = NSDraggingFormationDefault;
      dragInfo.validItemCount = 1;

      const NSDragOperation op = [view draggingEntered:dragInfo];
      if (op == NSDragOperationNone)
        continue;

      BOOL prepared = YES;
      if ([view respondsToSelector:@selector(prepareForDragOperation:)])
        prepared = [view prepareForDragOperation:dragInfo];

      if (!prepared) {
        if ([view respondsToSelector:@selector(draggingExited:)])
          [view draggingExited:dragInfo];
        continue;
      }

      (void)[view performDragOperation:dragInfo];
      if ([view respondsToSelector:@selector(concludeDragOperation:)])
        [view concludeDragOperation:dragInfo];

      // Kontakt starts loading the .nki asynchronously and may return NO from
      // performDragOperation:. Once draggingEntered: + prepareForDragOperation:
      // succeeded and performDragOperation: was invoked, never drop again.
      return true;
    }
  }
  JUCE_END_IGNORE_WARNINGS_GCC_LIKE

  return false;
}

} // namespace standalonevst

#endif
