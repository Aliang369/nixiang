package com.starry.menu.model;

public final class InvokeError {
    private final ErrorCode code;
    private final String message;

    public InvokeError(ErrorCode code, String message) {
        this.code = code == null ? ErrorCode.INTERNAL : code;
        this.message = message == null ? "" : message;
    }

    public ErrorCode code() { return code; }
    public String message() { return message; }
}
