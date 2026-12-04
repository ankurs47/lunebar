namespace Lunebar.Testing {
    // A config folder in a fresh temporary directory, removed with its files when freed.
    public class TempConfig {
        public string path;

        public TempConfig () throws Error {
            path = DirUtils.make_tmp ("lunebar-test-XXXXXX");
        }

        // Writes `text` to `relative`, creating folders on the way; returns the file's path.
        public string write (string relative, string text) throws Error {
            var file = Path.build_filename (path, relative);
            DirUtils.create_with_parents (Path.get_dirname (file), 0755);
            FileUtils.set_contents (file, text);
            return file;
        }

        public string file (string relative) {
            return Path.build_filename (path, relative);
        }

        ~TempConfig () {
            remove_tree (File.new_for_path (path));
        }

        private static void remove_tree (File dir) {
            try {
                var children = dir.enumerate_children ("standard::name,standard::type", NOFOLLOW_SYMLINKS);
                FileInfo? info;
                while ((info = children.next_file ()) != null) {
                    var child = dir.get_child (info.get_name ());
                    if (info.get_file_type () == FileType.DIRECTORY) remove_tree (child);
                    else child.delete ();
                }
                dir.delete ();
            } catch (Error e) {
                warning ("can't remove %s: %s", dir.get_path (), e.message);
            }
        }
    }
}
