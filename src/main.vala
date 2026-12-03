// Entry point. The bar arrives in phase 1; until then this proves the toolchain and dependencies.
int main (string[] args) {
    if ("--version" in args) {
        print ("lunebar %s\n", Lunebar.VERSION);
        return 0;
    }
    printerr ("lunebar %s: nothing to run yet\n", Lunebar.VERSION);
    return 1;
}
