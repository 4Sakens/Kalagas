.class public Lcom/kalagas/hello/MainActivity;
.super Landroid/app/Activity;

.method static constructor <clinit>()V
    .locals 1
    const-string v0, "hello"
    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V
    return-void
.end method

.method public constructor <init>()V
    .locals 0
    invoke-direct {p0}, Landroid/app/Activity;-><init>()V
    return-void
.end method

.method public native draw_frame(FJ)V
.end method

.method public static native add(II)I
.end method

.method public static native add([ILjava/lang/String;)Ljava/lang/String;
.end method
