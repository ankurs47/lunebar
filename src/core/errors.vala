namespace Lunebar {
    // A config value Lunebar can't use. The message names the key and, where it can, a fix.
    public errordomain ConfigError {
        INVALID,
    }

    // An operation whose outcome matters failed (services.md, "Methods: sync or async"). The
    // message is `<service>: <action>: <reason>`; JS sees it as the Promise's rejection.
    public errordomain ActionError {
        FAILED,
    }

    // The error `service`'s `action` rejects with when it failed with `reason`. A cancellation is
    // passed on as it is, so the JS layer turns it into an AbortError.
    [GIR (visible = false)]
    public Error action_failed (string service, string action, Error reason) {
        if (reason is IOError.CANCELLED) return reason.copy ();
        return new ActionError.FAILED ("%s: %s: %s", service, action, reason.message);
    }
}
