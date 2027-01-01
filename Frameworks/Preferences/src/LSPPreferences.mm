#import "LSPPreferences.h"
#import "Keys.h"
#import <OakAppKit/NSImage Additions.h>
#import <OakAppKit/OakUIConstructionFunctions.h>

@interface LSPPreferences () <NSTextViewDelegate>
{
	NSTextView* serversTextView;
	NSTextField* validationLabel;
}
@end

@implementation LSPPreferences
- (id)init
{
	if(self = [super initWithNibName:nil label:@"Language Servers" image:[NSImage imageNamed:@"Language Servers" inSameBundleAsClass:[self class]]])
	{
		self.defaultsProperties = @{
			@"lspEnabled": kUserDefaultsLSPEnabledKey,
		};
	}
	return self;
}

- (void)loadView
{
	NSButton* enabledCheckBox = OakCreateCheckBox(@"Enable language servers");

	serversTextView = [[NSTextView alloc] initWithFrame:NSZeroRect];
	serversTextView.font = [NSFont userFixedPitchFontOfSize:0];
	serversTextView.automaticQuoteSubstitutionEnabled = NO;
	serversTextView.automaticDashSubstitutionEnabled = NO;
	serversTextView.automaticTextReplacementEnabled = NO;
	serversTextView.automaticSpellingCorrectionEnabled = NO;
	serversTextView.richText = NO;
	serversTextView.delegate = self;
	serversTextView.autoresizingMask = NSViewWidthSizable;
	serversTextView.string = [NSUserDefaults.standardUserDefaults stringForKey:kUserDefaultsLSPServersKey] ?: @"";
	serversTextView.textContainerInset = NSMakeSize(4, 4);

	NSScrollView* scrollView = [[NSScrollView alloc] initWithFrame:NSZeroRect];
	scrollView.hasVerticalScroller = YES;
	scrollView.autohidesScrollers = YES;
	scrollView.borderType = NSBezelBorder;
	scrollView.documentView = serversTextView;
	[scrollView.heightAnchor constraintEqualToConstant:120].active = YES;

	NSFont* smallFont = [NSFont messageFontOfSize:[NSFont systemFontSizeForControlSize:NSControlSizeSmall]];
	NSTextField* helpLabel = OakCreateLabel(@"JSON object mapping language ids to {\"command\", \"args\"}, e.g.\n{\"python\": {\"command\": \"pyright-langserver\", \"args\": [\"--stdio\"]}}", smallFont, NSTextAlignmentLeft, NSLineBreakByWordWrapping);
	validationLabel = OakCreateLabel(@"", smallFont, NSTextAlignmentLeft, NSLineBreakByWordWrapping);
	validationLabel.textColor = [NSColor systemRedColor];

	NSGridView* gridView = [NSGridView gridViewWithViews:@[
		@[ OakCreateLabel(@"Language servers:"), enabledCheckBox ],
		@[ ],
		@[ OakCreateLabel(@"Server overrides:"), scrollView ],
		@[ NSGridCell.emptyContentView,         helpLabel ],
		@[ NSGridCell.emptyContentView,         validationLabel ],
	]];

	[gridView cellAtColumnIndex:1 rowIndex:2].xPlacement = NSGridCellPlacementFill;
	self.view = OakSetupGridViewWithSeparators(gridView, { 1 });

	[enabledCheckBox bind:NSValueBinding toObject:self withKeyPath:@"lspEnabled" options:nil];
}

- (BOOL)saveServersJSON
{
	NSString* text = [serversTextView.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
	if(text.length == 0)
	{
		validationLabel.stringValue = @"";
		[NSUserDefaults.standardUserDefaults removeObjectForKey:kUserDefaultsLSPServersKey];
		return YES;
	}

	NSError* error = nil;
	id parsed = [NSJSONSerialization JSONObjectWithData:[text dataUsingEncoding:NSUTF8StringEncoding] options:0 error:&error];
	if(![parsed isKindOfClass:[NSDictionary class]])
	{
		validationLabel.stringValue = error ? error.localizedDescription : @"Expected a JSON object mapping language ids to server configurations.";
		return NO;
	}

	validationLabel.stringValue = @"";
	[NSUserDefaults.standardUserDefaults setObject:text forKey:kUserDefaultsLSPServersKey];
	return YES;
}

- (void)textDidEndEditing:(NSNotification*)notification
{
	[self saveServersJSON];
}

- (BOOL)commitEditing
{
	return [self saveServersJSON];
}

// Save the overrides when the window closes, even if the text view still has focus.
- (void)viewDidAppear
{
	[super viewDidAppear];
	[NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:nil];
	[NSNotificationCenter.defaultCenter addObserver:self selector:@selector(saveServersOnWindowClose:) name:NSWindowWillCloseNotification object:self.view.window];
}

- (void)viewWillDisappear
{
	[NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:nil];
	[self saveServersJSON];
	[super viewWillDisappear];
}

- (void)saveServersOnWindowClose:(NSNotification*)aNotification
{
	[self saveServersJSON];
}
@end
