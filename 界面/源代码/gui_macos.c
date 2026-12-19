/*
 * Mesa's double-clickable native macOS window.
 *
 * This file is C11.  AppKit is driven through the Objective-C runtime's C
 * API (objc_msgSend + sel_registerName).  The bundle contains a native
 * executable and its metadata only; there is no launcher script.
 */

#include "mesa.h"

#include <CoreGraphics/CGGeometry.h>
#include <objc/message.h>
#include <objc/runtime.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct objc_object *MesaId;

static MesaId g_window;
static MesaId g_source_view;
static MesaId g_output_view;
static MesaId g_status_label;
static MesaId g_popup;
static MesaId g_run_button;
static MesaId g_clear_button;
static MesaId g_actions;
static MesaId g_delegate;

static SEL sel(const char *name) {
    return sel_registerName(name);
}

static MesaId class_object(const char *name) {
    return (MesaId)(Class)objc_getClass(name);
}

static MesaId msg0(MesaId receiver, const char *name) {
    return ((MesaId(*)(MesaId, SEL))objc_msgSend)(receiver, sel(name));
}

static void void0(MesaId receiver, const char *name) {
    ((void (*)(MesaId, SEL))objc_msgSend)(receiver, sel(name));
}

static void void1(MesaId receiver, const char *name, MesaId arg) {
    ((void (*)(MesaId, SEL, MesaId))objc_msgSend)(receiver, sel(name), arg);
}

static void void1_bool(MesaId receiver, const char *name, bool value) {
    ((void (*)(MesaId, SEL, bool))objc_msgSend)(receiver, sel(name), value);
}

static void void1_long(MesaId receiver, const char *name, long value) {
    ((void (*)(MesaId, SEL, long))objc_msgSend)(receiver, sel(name), value);
}

static void void1_ulong(MesaId receiver, const char *name,
                        unsigned long value) {
    ((void (*)(MesaId, SEL, unsigned long))objc_msgSend)(receiver, sel(name),
                                                          value);
}

/* -[NSControl setAction:] takes a selector, not an object. */
static void void1_selector(MesaId receiver, const char *name, SEL action) {
    ((void (*)(MesaId, SEL, SEL))objc_msgSend)(receiver, sel(name), action);
}

static void void1_rect(MesaId receiver, const char *name, CGRect rect) {
    ((void (*)(MesaId, SEL, CGRect))objc_msgSend)(receiver, sel(name), rect);
}

static void void1_size(MesaId receiver, const char *name, CGSize size) {
    ((void (*)(MesaId, SEL, CGSize))objc_msgSend)(receiver, sel(name), size);
}

static long long0(MesaId receiver, const char *name) {
    return ((long (*)(MesaId, SEL))objc_msgSend)(receiver, sel(name));
}

static MesaId ns_string(const char *utf8) {
    return ((MesaId(*)(MesaId, SEL, const char *))objc_msgSend)(
        class_object("NSString"), sel("stringWithUTF8String:"),
        utf8 ? utf8 : "");
}

static const char *ns_utf8(MesaId string) {
    return ((const char *(*)(MesaId, SEL))objc_msgSend)(string,
                                                         sel("UTF8String"));
}

static MesaId alloc_init(const char *class_name) {
    MesaId object = msg0(class_object(class_name), "alloc");
    return msg0(object, "init");
}

static MesaId alloc_init_rect(const char *class_name, const char *selector,
                              CGRect rect) {
    MesaId object = msg0(class_object(class_name), "alloc");
    return ((MesaId(*)(MesaId, SEL, CGRect))objc_msgSend)(object, sel(selector),
                                                           rect);
}

static MesaId make_label(MesaId parent, const char *text, CGRect frame,
                         MesaId font, MesaId color, int alignment) {
    MesaId label = ((MesaId(*)(MesaId, SEL, MesaId))objc_msgSend)(
        class_object("NSTextField"), sel("labelWithString:"), ns_string(text));
    void1(label, "setFont:", font);
    void1(label, "setTextColor:", color);
    void1_long(label, "setAlignment:", (long)alignment);
    void1_rect(label, "setFrame:", frame);
    void1(parent, "addSubview:", label);
    return label;
}

static MesaId system_font(double size, double weight) {
    return ((MesaId(*)(MesaId, SEL, double, double))objc_msgSend)(
        class_object("NSFont"), sel("systemFontOfSize:weight:"), size, weight);
}

static MesaId bold_font(double size) {
    return ((MesaId(*)(MesaId, SEL, double))objc_msgSend)(
        class_object("NSFont"), sel("boldSystemFontOfSize:"), size);
}

static MesaId mono_font(double size, double weight) {
    return ((MesaId(*)(MesaId, SEL, double, double))objc_msgSend)(
        class_object("NSFont"), sel("monospacedSystemFontOfSize:weight:"),
        size, weight);
}

static MesaId make_text_view(MesaId parent, CGRect scroll_frame,
                             bool editable, double font_size) {
    MesaId scroll =
        alloc_init_rect("NSScrollView", "initWithFrame:", scroll_frame);
    void1_bool(scroll, "setHasVerticalScroller:", true);
    void1_bool(scroll, "setAutohidesScrollers:", true);
    void1_long(scroll, "setBorderType:", 2); /* NSBezelBorder */
    void1_bool(scroll, "setDrawsBackground:", true);

    CGRect view_frame =
        CGRectMake(0, 0, scroll_frame.size.width - 2,
                   scroll_frame.size.height - 2);
    MesaId text_view = alloc_init_rect("NSTextView", "initWithFrame:",
                                       view_frame);
    void1(text_view, "setFont:", mono_font(font_size, 0.0));
    void1(text_view, "setTextColor:", msg0(class_object("NSColor"),
                                            "textColor"));
    void1(text_view, "setBackgroundColor:",
          msg0(class_object("NSColor"), "textBackgroundColor"));
    void1_bool(text_view, "setEditable:", editable);
    void1_bool(text_view, "setSelectable:", true);
    void1_bool(text_view, "setRichText:", false);
    void1_bool(text_view, "setHorizontallyResizable:", false);
    void1_bool(text_view, "setVerticallyResizable:", true);
    void1_ulong(text_view, "setAutoresizingMask:", 2); /* NSViewWidthSizable */
    void1_size(text_view, "setMinSize:", CGSizeMake(0, 0));
    void1_size(text_view, "setMaxSize:", CGSizeMake(1e7, 1e7));
    void1_size(text_view, "setTextContainerInset:", CGSizeMake(8, 8));
    if (editable) {
        void1_bool(text_view, "setAllowsUndo:", true);
        void1_bool(text_view, "setAutomaticQuoteSubstitutionEnabled:", false);
        void1_bool(text_view, "setAutomaticDashSubstitutionEnabled:", false);
        void1_bool(text_view, "setAutomaticTextReplacementEnabled:", false);
        void1_bool(text_view, "setSmartInsertDeleteEnabled:", false);
    }
    MesaId container = msg0(text_view, "textContainer");
    void1_bool(container, "setWidthTracksTextView:", true);
    void1_size(container, "setContainerSize:",
               CGSizeMake(view_frame.size.width - 16, 1e7));
    void1(scroll, "setDocumentView:", text_view);
    void1(parent, "addSubview:", scroll);
    return text_view;
}

static void set_status(const char *text, bool ok) {
    void1(g_status_label, "setStringValue:", ns_string(text));
    MesaId colors = class_object("NSColor");
    void1(g_status_label, "setTextColor:",
          msg0(colors, ok ? "systemGreenColor" : "systemRedColor"));
}

static void gui_run_source(void) {
    MesaId source_obj = msg0(g_source_view, "string");
    const char *source = ns_utf8(source_obj);
    if (!source) source = "";
    MesaReport report = mesa_execute(source);

    MesaString display;
    mesa_string_init(&display);
    if (report.output && report.output[0]) {
        mesa_string_append(&display, report.output);
        if (report.error.message) mesa_string_append_char(&display, '\n');
    }
    if (report.error.message) {
        char *rendered = mesa_error_render(&report.error);
        mesa_string_append(&display, rendered);
        free(rendered);
    }
    if (display.len == 0) {
        mesa_string_append(&display, "— کوئی اخراج نہیں —");
    }
    void1(g_output_view, "setString:", ns_string(display.data));
    mesa_string_free(&display);

    if (report.error.message) {
        char *message = NULL;
        int need = snprintf(NULL, 0, "خرابی · سطر %zu · نیچے تفصیل دیکھیں",
                            report.error.line);
        if (need >= 0) {
            message = malloc((size_t)need + 1);
            if (message) {
                snprintf(message, (size_t)need + 1,
                         "خرابی · سطر %zu · نیچے تفصیل دیکھیں",
                         report.error.line);
            }
        }
        set_status(message ? message : "خرابی", false);
        free(message);
    } else {
        char message[160];
        snprintf(message, sizeof(message), "چلایا گیا · %zu خلیے · %zu نتائج",
                 report.cell_count, report.show_count);
        set_status(message, true);
    }
    mesa_report_free(&report);
}

static void action_run(MesaId self, SEL command, MesaId sender) {
    (void)self;
    (void)command;
    (void)sender;
    gui_run_source();
}

static void action_clear(MesaId self, SEL command, MesaId sender) {
    (void)self;
    (void)command;
    (void)sender;
    void1(g_source_view, "setString:", ns_string(""));
    void1(g_output_view, "setString:", ns_string("— کوئی اخراج نہیں —"));
    set_status("صاف · ماخذ اور اخراج خالی ہیں", true);
}

static void action_quit(MesaId self, SEL command, MesaId sender) {
    (void)self;
    (void)command;
    (void)sender;
    ((void (*)(MesaId, SEL, MesaId))objc_msgSend)(
        msg0(class_object("NSApplication"), "sharedApplication"),
        sel("terminate:"), (MesaId)0);
}

static void action_example(MesaId self, SEL command, MesaId sender) {
    (void)self;
    (void)command;
    (void)sender;
    long index = long0(g_popup, "indexOfSelectedItem");
    if (index < 0 || (size_t)index >= MESA_EXAMPLE_COUNT) return;
    void1(g_source_view, "setString:",
          ns_string(MESA_EXAMPLES[index].source));
    gui_run_source();
}

static bool application_should_terminate(MesaId self, SEL command,
                                         MesaId sender) {
    (void)self;
    (void)command;
    (void)sender;
    return true;
}

static void application_did_finish_launching(MesaId self, SEL command,
                                              MesaId notification) {
    (void)self;
    (void)command;
    (void)notification;
    if (g_window) {
        MesaId application = msg0(class_object("NSApplication"),
                                  "sharedApplication");
        void1_bool(application, "activateIgnoringOtherApps:", true);
        void1(g_window, "makeKeyAndOrderFront:", (MesaId)0);
    }
}

static MesaId make_menu_item(const char *title, SEL action,
                             const char *key_equivalent) {
    MesaId allocated = msg0(class_object("NSMenuItem"), "alloc");
    return ((MesaId(*)(MesaId, SEL, MesaId, SEL, MesaId))objc_msgSend)(
        allocated, sel("initWithTitle:action:keyEquivalent:"), ns_string(title),
        action, ns_string(key_equivalent ? key_equivalent : ""));
}

static void add_menu_item(MesaId menu, const char *title, const char *action,
                          const char *key) {
    MesaId item = make_menu_item(title, action ? sel(action) : (SEL)0, key);
    void1(menu, "addItem:", item);
}

static void install_menu_bar(MesaId application) {
    MesaId main_menu = alloc_init("NSMenu");
    MesaId app_item = make_menu_item("Mesa", (SEL)0, "");
    MesaId app_menu = alloc_init("NSMenu");
    add_menu_item(app_menu, "Quit Mesa", "terminate:", "q");
    void1(app_item, "setSubmenu:", app_menu);
    void1(main_menu, "addItem:", app_item);

    MesaId edit_item = make_menu_item("Edit", (SEL)0, "");
    MesaId edit_menu = alloc_init("NSMenu");
    add_menu_item(edit_menu, "Undo", "undo:", "z");
    add_menu_item(edit_menu, "Redo", "redo:", "Z");
    add_menu_item(edit_menu, "Cut", "cut:", "x");
    add_menu_item(edit_menu, "Copy", "copy:", "c");
    add_menu_item(edit_menu, "Paste", "paste:", "v");
    add_menu_item(edit_menu, "Select All", "selectAll:", "a");
    void1(edit_item, "setSubmenu:", edit_menu);
    void1(main_menu, "addItem:", edit_item);
    void1(application, "setMainMenu:", main_menu);
}

static MesaId make_button(MesaId parent, const char *title, CGRect frame,
                          SEL action) {
    MesaId button = ((MesaId(*)(MesaId, SEL, MesaId, MesaId, SEL))objc_msgSend)(
        class_object("NSButton"), sel("buttonWithTitle:target:action:"),
        ns_string(title), g_actions, action);
    void1_rect(button, "setFrame:", frame);
    void1(parent, "addSubview:", button);
    return button;
}

static void build_ui(void) {
    /* Window creation.  NSWindowStyleMaskTitled|Closable|Miniaturizable. */
    MesaId window = msg0(class_object("NSWindow"), "alloc");
    window = ((MesaId(*)(MesaId, SEL, CGRect, unsigned long, unsigned long,
                         bool))objc_msgSend)(
        window, sel("initWithContentRect:styleMask:backing:defer:"),
        CGRectMake(0, 0, 1100, 760),
        1UL | 2UL | 4UL, /* titled, closable, miniaturizable */
        2UL,             /* NSBackingStoreBuffered */
        false);
    g_window = window;
    void1(window, "setTitle:", ns_string("Mesa — میسا"));
    void1_bool(window, "setReleasedWhenClosed:", false);
    void0(window, "center");
    MesaId content = msg0(window, "contentView");

    /* Colours and fonts.  These are system semantic colours, so the window
     * follows light/dark appearance automatically. */
    MesaId colors = class_object("NSColor");
    MesaId label_color = msg0(colors, "labelColor");
    MesaId secondary_color = msg0(colors, "secondaryLabelColor");
    MesaId title_font = bold_font(25);
    MesaId subtitle_font = system_font(13, 0.0);
    MesaId section_font = system_font(13, 0.3);
    MesaId control_font = system_font(13, 0.0);
    make_label(content, "Mesa · میسا شیٹ", CGRectMake(24, 711, 1052, 34),
               title_font, label_color, 0);
    make_label(content,
               "C11 interpreter · .mesa · اردو پروگرامنگ، ورک شیٹ فارمولے اور فائل IO",
               CGRectMake(25, 686, 1051, 22), subtitle_font,
               secondary_color, 0);

    /* Action callbacks are C functions registered as Objective-C methods on
     * the MesaActions class (defined in main before this function runs). */
    g_popup = ((MesaId(*)(MesaId, SEL, CGRect, bool))objc_msgSend)(
        msg0(class_object("NSPopUpButton"), "alloc"),
        sel("initWithFrame:pullsDown:"), CGRectMake(24, 647, 274, 30), false);
    for (size_t i = 0; i < MESA_EXAMPLE_COUNT; i++) {
        MesaString title;
        mesa_string_init(&title);
        mesa_string_appendf(&title, "%s  ·  %s", MESA_EXAMPLES[i].file,
                            MESA_EXAMPLES[i].title);
        void1(g_popup, "addItemWithTitle:", ns_string(title.data));
        mesa_string_free(&title);
    }
    void1(g_popup, "setTarget:", g_actions);
    void1_selector(g_popup, "setAction:", sel("exampleChanged:"));
    void1_long(g_popup, "selectItemAtIndex:", 0);
    void1_rect(g_popup, "setFrame:", CGRectMake(24, 647, 274, 30));
    void1(g_popup, "setFont:", control_font);
    void1(content, "addSubview:", g_popup);

    g_run_button =
        make_button(content, "Run · چلائیں", CGRectMake(310, 647, 112, 30),
                    sel("runClicked:"));
    g_clear_button =
        make_button(content, "Clear · صاف", CGRectMake(434, 647, 104, 30),
                    sel("clearClicked:"));
    make_button(content, "Quit · اختتام", CGRectMake(968, 647, 108, 30),
                sel("quitClicked:"));

    g_status_label =
        make_label(content, "آمادہ", CGRectMake(552, 650, 404, 24),
                   system_font(13, 0.23), secondary_color, 1);

    make_label(content, "Source · ماخذ", CGRectMake(24, 613, 1052, 21),
               section_font, label_color, 0);
    g_source_view = make_text_view(content, CGRectMake(24, 342, 1052, 263),
                                   true, 13);

    make_label(content, "Output · اخراج", CGRectMake(24, 311, 1052, 21),
               section_font, label_color, 0);
    g_output_view = make_text_view(content, CGRectMake(24, 28, 1052, 276),
                                   false, 13);
    /* Load the first worksheet and run it once. */
    void1(g_source_view, "setString:", ns_string(MESA_EXAMPLES[0].source));
    gui_run_source();
}

static Class register_actions_class(void) {
    Class cls = objc_allocateClassPair((Class)class_object("NSObject"),
                                       "MesaActions", 0);
    if (!cls) return (Class)class_object("NSObject");
    class_addMethod(cls, sel("runClicked:"), (IMP)action_run, "v@:@");
    class_addMethod(cls, sel("clearClicked:"), (IMP)action_clear, "v@:@");
    class_addMethod(cls, sel("quitClicked:"), (IMP)action_quit, "v@:@");
    class_addMethod(cls, sel("exampleChanged:"), (IMP)action_example, "v@:@");
    objc_registerClassPair(cls);
    return cls;
}

static Class register_delegate_class(void) {
    Class cls = objc_allocateClassPair((Class)class_object("NSObject"),
                                       "MesaAppDelegate", 0);
    if (!cls) return (Class)class_object("NSObject");
    class_addMethod(cls,
                    sel("applicationShouldTerminateAfterLastWindowClosed:"),
                    (IMP)application_should_terminate, "B@:@");
    class_addMethod(cls, sel("applicationDidFinishLaunching:"),
                    (IMP)application_did_finish_launching, "v@:@");
    objc_registerClassPair(cls);
    return cls;
}

int main(void) {
    mesa_runtime_init();
    MesaId pool = alloc_init("NSAutoreleasePool");
    MesaId application =
        msg0(class_object("NSApplication"), "sharedApplication");
    void1_long(application, "setActivationPolicy:", 0); /* regular app */

    Class actions_class = register_actions_class();
    g_actions = class_createInstance(actions_class, 0);
    g_actions = msg0(g_actions, "init");

    Class delegate_class = register_delegate_class();
    g_delegate = class_createInstance(delegate_class, 0);
    g_delegate = msg0(g_delegate, "init");
    void1(application, "setDelegate:", g_delegate);

    install_menu_bar(application);
    build_ui();
    void0(application, "run");
    void0(pool, "drain");
    return 0;
}
