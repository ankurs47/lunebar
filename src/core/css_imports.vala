namespace Lunebar {
    // The files a CSS file pulls in with `@import`, which GTK doesn't report, so they can be watched
    // too (theming.md, "Hot reload and theme switching").
    [GIR (visible = false)]
    public class CssImports {
        private static Regex? comment;
        private static Regex? import;

        // The targets of `css`'s `@import` rules as written: `@import "a.css";`, `url(a.css)`,
        // `url('a.css')`. Rules inside comments don't count.
        public static string[] targets (string css) {
            compile_patterns ();
            string[] found = {};
            try {
                var text = comment.replace (css, -1, 0, "");
                MatchInfo match;
                for (import.match (text, 0, out match); match.matches (); match.next ()) {
                    var quoted = match.fetch_named ("quoted");
                    found += quoted != null && quoted != "" ? quoted : match.fetch_named ("bare");
                }
            } catch (RegexError e) {
                assert_not_reached ();
            }
            return found;
        }

        // `file` and every local file it imports, directly or through others, each once; files
        // that can't be read are included (creating one should reload), not followed.
        public static string[] closure (File file) {
            var files = new GenericArray<string> ();
            add_with_imports (file, files);
            return files.data;
        }

        private static void add_with_imports (File file, GenericArray<string> files) {
            var path = file.get_path ();
            if (path == null || files.find_with_equal_func (path, str_equal)) return;
            files.add (path);
            string text;
            try {
                FileUtils.get_contents (path, out text);
            } catch (FileError e) {
                return;
            }
            var folder = file.get_parent ();
            foreach (unowned var target in targets (text)) {
                if (Uri.peek_scheme (target) == null) add_with_imports (folder.resolve_relative_path (target), files);
            }
        }

        private static void compile_patterns () {
            if (import != null) return;
            try {
                comment = new Regex ("/\\*.*?\\*/", RegexCompileFlags.DOTALL);
                import = new Regex (
                    "@import\\s+(?:url\\(\\s*)?(?:([\"'])(?<quoted>[^\"']*)\\1|(?<bare>[^\\s\"');]+))");
            } catch (RegexError e) {
                assert_not_reached ();
            }
        }
    }
}
