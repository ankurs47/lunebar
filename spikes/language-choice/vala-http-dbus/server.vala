// Local HTTP server for the client benchmark: serves the two JSON files with keep-alive.
int main () {
    uint8[] event, gh;
    try { FileUtils.get_data ("event.json", out event); FileUtils.get_data ("gh.json", out gh); }
    catch (Error e) { error (e.message); }
    var server = new Soup.Server ("server-header", "bench");
    server.add_handler (null, (srv, msg, path) => {
        msg.set_status (200, null);
        msg.set_response ("application/json", Soup.MemoryUse.STATIC, path == "/gh" ? gh : event);
    });
    try { server.listen_local (18765, 0); } catch (Error e) { error (e.message); }
    new MainLoop ().run ();
    return 0;
}
