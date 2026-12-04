using Lunebar;

void test_levels_from_glib () {
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_DEBUG) == LogLevel.DEBUG);
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_INFO) == LogLevel.INFO);
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_MESSAGE) == LogLevel.INFO);
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_WARNING) == LogLevel.WARN);
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_CRITICAL) == LogLevel.ERROR);
    assert_true (LogLevel.from_flags (LogLevelFlags.LEVEL_ERROR | LogLevelFlags.FLAG_FATAL) == LogLevel.ERROR);
    // Lunebar's `error` must not abort, as GLib's ERROR does.
    assert_true (LogLevel.ERROR.to_flags () == LogLevelFlags.LEVEL_CRITICAL);
}

void test_sources_and_domains () {
    assert_cmpstr (LogDomain.for_source ("core"), EQ, "Lunebar");
    assert_cmpstr (LogDomain.for_source ("network"), EQ, "Lunebar-network");
    assert_cmpstr (LogDomain.label ("Lunebar"), EQ, "core");
    assert_cmpstr (LogDomain.label ("Lunebar-network"), EQ, "network");
    assert_cmpstr (LogDomain.label ("Gtk"), EQ, "Gtk");
    assert_cmpstr (LogDomain.label (null), EQ, "-");
    assert_false (LogDomain.is_lunebar ("LunebarX"));
    assert_false (LogDomain.is_lunebar (null));
}

void test_filter_threshold () {
    var filter = new LogFilter (LogLevel.INFO, null);
    assert_false (filter.shows (LogLevel.DEBUG, "Lunebar"));
    assert_true (filter.shows (LogLevel.INFO, "Lunebar-network"));
    assert_true (filter.shows (LogLevel.WARN, "Gtk"));
    filter.threshold = LogLevel.DEBUG;
    assert_true (filter.shows (LogLevel.DEBUG, "Lunebar"));
    // A library's debug messages need G_MESSAGES_DEBUG, whatever Lunebar's level.
    assert_false (filter.shows (LogLevel.DEBUG, "Gtk"));
}

void test_filter_messages_debug () {
    var filter = new LogFilter (LogLevel.INFO, "Gtk,Gjs");
    assert_true (filter.shows (LogLevel.DEBUG, "Gtk"));
    assert_true (filter.shows (LogLevel.DEBUG, "Gjs"));
    assert_false (filter.shows (LogLevel.DEBUG, "Gdk"));
    // It doesn't change Lunebar's own sources.
    assert_false (filter.shows (LogLevel.DEBUG, "Lunebar"));
    assert_true (new LogFilter (LogLevel.INFO, "all").shows (LogLevel.DEBUG, null));
    assert_false (new LogFilter (LogLevel.INFO, "all").shows (LogLevel.DEBUG, "Lunebar-core"));
}

void test_line_format () {
    var time = new DateTime.local (2026, 12, 3, 10, 42, 7.381);
    assert_cmpstr (LogLine.format (time, LogLevel.WARN, "config", "widgets/github.js", 12, "rate limited"), EQ,
                   "10:42:07.381 W config  widgets/github.js:12: rate limited\n");
    assert_cmpstr (LogLine.format (time, LogLevel.INFO, "network", null, 0, "connected"), EQ,
                   "10:42:07.381 I network connected\n");
}

// What the process's log writer last received: the level and the fields as `KEY=value` lines.
LogLevelFlags logged_level;
string logged;

LogWriterOutput capture (LogLevelFlags flags, GLib.LogField[] fields) {
    logged_level = flags;
    logged = "";
    foreach (unowned var f in fields) logged += "%s=%s\n".printf (f.key, (string) f.value);
    return LogWriterOutput.HANDLED;
}

void test_levels_log_under_the_source () {
    Lunebar.Log.debug ("network", "polled");
    assert_true (logged_level == LogLevelFlags.LEVEL_DEBUG);
    Lunebar.Log.error ("network", "broken");
    assert_true (logged_level == LogLevelFlags.LEVEL_CRITICAL);
    Lunebar.Log.warn ("network", "%d access points gone", 3);
    assert_true (logged_level == LogLevelFlags.LEVEL_WARNING);
    assert_true (logged.has_prefix ("MESSAGE=3 access points gone\nGLIB_DOMAIN=Lunebar-network\n"
                                    + "LUNEBAR_SOURCE=network\nCODE_FILE=log.vala\nCODE_LINE="));
    Lunebar.Log.info ("core", "started");
    assert_true (logged_level == LogLevelFlags.LEVEL_INFO);
    assert_true ("MESSAGE=started\nGLIB_DOMAIN=Lunebar\n" in logged);
}

void test_call_site_strip () {
    string? file;
    int line;
    assert_cmpstr (CallSite.strip ("bars.vala:91: no bar for %s", out file, out line), EQ, "no bar for %s");
    assert_cmpstr (file, EQ, "bars.vala");
    assert_cmpint (line, EQ, 91);
    // Without a prefix, the message is kept whole, even when it has a colon of its own.
    assert_cmpstr (CallSite.strip ("rate: 5", out file, out line), EQ, "rate: 5");
    assert_null (file);
    assert_cmpstr (CallSite.strip ("no colon", out file, out line), EQ, "no colon");
}

void test_with_carries_the_failure () {
    var failure = new FileError.NOENT ("no such file");
    Lunebar.Log.with (failure).warn ("network", "can't read %s", "state.json");
    assert_true (logged_level == LogLevelFlags.LEVEL_WARNING);
    assert_true (logged.has_prefix ("MESSAGE=can't read state.json: no such file\n"));
    assert_true ("\nCODE_FILE=log.vala\n" in logged);
    assert_true (logged.has_suffix ("LUNEBAR_ERROR_DOMAIN=g-file-error-quark\nLUNEBAR_ERROR_CODE=%d\n"
                                    .printf (FileError.NOENT)));
    Lunebar.Log.with (failure).error ("core", "broken");
    assert_true (logged_level == LogLevelFlags.LEVEL_CRITICAL);
    Lunebar.Log.with (failure).debug ("core", "skipped");
    assert_true (logged_level == LogLevelFlags.LEVEL_DEBUG);
    Lunebar.Log.with (failure).info ("core", "retrying");
    assert_true (logged_level == LogLevelFlags.LEVEL_INFO);
}

void test_bound_source () {
    var log = Lunebar.Log.source ("network");
    log.warn ("%d access points gone", 3);
    assert_true (logged_level == LogLevelFlags.LEVEL_WARNING);
    assert_true (logged.has_prefix ("MESSAGE=3 access points gone\nGLIB_DOMAIN=Lunebar-network\n"
                                    + "LUNEBAR_SOURCE=network\nCODE_FILE=log.vala\nCODE_LINE="));
    log.debug ("polled");
    assert_true (logged_level == LogLevelFlags.LEVEL_DEBUG);
    log.info ("connected");
    assert_true (logged_level == LogLevelFlags.LEVEL_INFO);
    log.error ("broken");
    assert_true (logged_level == LogLevelFlags.LEVEL_CRITICAL);

    log.with (new FileError.NOENT ("no such file")).warn ("can't read %s", "state.json");
    assert_true (logged_level == LogLevelFlags.LEVEL_WARNING);
    assert_true (logged.has_prefix ("MESSAGE=can't read state.json: no such file\n"
                                    + "GLIB_DOMAIN=Lunebar-network\nLUNEBAR_SOURCE=network\n"));
    assert_true ("\nLUNEBAR_ERROR_DOMAIN=g-file-error-quark\n" in logged);
}

// Below the filter's level, nothing is formatted or sent to the writer.
void test_filtered_levels_skip_the_writer () {
    Lunebar.Log.filter = new LogFilter (LogLevel.INFO, null);
    logged = "";
    assert_false (Lunebar.Log.enabled (LogLevel.DEBUG, "network"));
    Lunebar.Log.debug ("network", "%s", "polled");
    assert_cmpstr (logged, EQ, "");
    assert_true (Lunebar.Log.enabled (LogLevel.INFO, "network"));
    var log = Lunebar.Log.source ("network");
    assert_false (log.enabled (LogLevel.DEBUG));
    log.debug ("%s", "polled");
    log.with (new FileError.NOENT ("no such file")).debug ("skipped");
    assert_cmpstr (logged, EQ, "");
    Lunebar.Log.filter = null;
}

void test_console_carries_widget_and_frame () {
    Lunebar.Log.console (LogLevel.WARN, "config", "clock", "init.js", 3, "late");
    assert_true (logged_level == LogLevelFlags.LEVEL_WARNING);
    assert_cmpstr (logged, EQ, "MESSAGE=late\nGLIB_DOMAIN=Lunebar-config\nLUNEBAR_SOURCE=config\n"
                   + "LUNEBAR_WIDGET=clock\nCODE_FILE=init.js\nCODE_LINE=3\n");
}

int main (string[] args) {
    Test.init (ref args);
    GLib.Log.set_writer_func (capture);
    Test.add_func ("/log/levels-from-glib", test_levels_from_glib);
    Test.add_func ("/log/sources-and-domains", test_sources_and_domains);
    Test.add_func ("/log/filter-threshold", test_filter_threshold);
    Test.add_func ("/log/filter-messages-debug", test_filter_messages_debug);
    Test.add_func ("/log/line-format", test_line_format);
    Test.add_func ("/log/levels-log-under-the-source", test_levels_log_under_the_source);
    Test.add_func ("/log/call-site-strip", test_call_site_strip);
    Test.add_func ("/log/with-carries-the-failure", test_with_carries_the_failure);
    Test.add_func ("/log/bound-source", test_bound_source);
    Test.add_func ("/log/filtered-levels-skip-the-writer", test_filtered_levels_skip_the_writer);
    Test.add_func ("/log/console-carries-widget-and-frame", test_console_carries_widget_and_frame);
    return Test.run ();
}
