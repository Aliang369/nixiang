.class Lcom/starry/boot/Strap$1;
.super Ljava/lang/Object;
.source "Strap.java"

# interfaces
.implements Ljava/lang/Runnable;


# annotations
.annotation system Ldalvik/annotation/EnclosingMethod;
    value = Lcom/starry/boot/Strap;->go(Landroid/content/Context;)V
.end annotation

.annotation system Ldalvik/annotation/InnerClass;
    accessFlags = 0x0
    name = null
.end annotation


# instance fields
.field final synthetic val$cxx:Ljava/io/File;

.field final synthetic val$dex:Ljava/io/File;

.field final synthetic val$so:Ljava/io/File;


# direct methods
.method constructor <init>(Ljava/io/File;Ljava/io/File;Ljava/io/File;)V
    .registers 4
    .annotation system Ldalvik/annotation/Signature;
        value = {
            "()V"
        }
    .end annotation

    .line 57
    iput-object p1, p0, Lcom/starry/boot/Strap$1;->val$so:Ljava/io/File;

    iput-object p2, p0, Lcom/starry/boot/Strap$1;->val$cxx:Ljava/io/File;

    iput-object p3, p0, Lcom/starry/boot/Strap$1;->val$dex:Ljava/io/File;

    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    return-void
.end method


# virtual methods
.method public run()V
    .registers 3

    .line 59
    const-wide/16 v0, 0x1f40

    :try_start_2
    invoke-static {v0, v1}, Ljava/lang/Thread;->sleep(J)V
    :try_end_5
    .catchall {:try_start_2 .. :try_end_5} :catchall_6

    goto :goto_7

    :catchall_6
    move-exception v0

    .line 60
    :goto_7
    :try_start_7
    iget-object v0, p0, Lcom/starry/boot/Strap$1;->val$so:Ljava/io/File;

    invoke-virtual {v0}, Ljava/io/File;->delete()Z

    iget-object v0, p0, Lcom/starry/boot/Strap$1;->val$cxx:Ljava/io/File;

    invoke-virtual {v0}, Ljava/io/File;->delete()Z

    iget-object v0, p0, Lcom/starry/boot/Strap$1;->val$dex:Ljava/io/File;

    invoke-virtual {v0}, Ljava/io/File;->delete()Z

    const-string v0, "payload deleted"

    # invokes: Lcom/starry/boot/Strap;->mark(Ljava/lang/String;)V
    invoke-static {v0}, Lcom/starry/boot/Strap;->access$000(Ljava/lang/String;)V
    :try_end_1b
    .catchall {:try_start_7 .. :try_end_1b} :catchall_1c

    goto :goto_1d

    .line 61
    :catchall_1c
    move-exception v0

    :goto_1d
    nop

    .line 62
    return-void
.end method
