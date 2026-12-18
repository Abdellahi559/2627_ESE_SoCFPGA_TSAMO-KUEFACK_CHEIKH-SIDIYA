// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/mod_devicetable.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/atomic.h>
#include <linux/poll.h>
#include <linux/slab.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ENSEA");
MODULE_DESCRIPTION("IP sprites : interruption frame + ecriture des sprites");

#define REG_CTRL      0x400
#define REG_IRQ_ACK   0x404
#define REG_COMMIT    0x408
#define REG_FRAME     0x40C
#define REG_BG        0x410
#define SPRITES_END   0x400
#define SPAN          0x800

struct game_dev {
    void __iomem *regs;
    wait_queue_head_t wq;
    atomic_t frame;              /* compteur de frames (incremente dans le handler) */
    struct miscdevice misc;
};

struct game_file {               /* une par open() */
    struct game_dev *dev;
    u32 last_seen;
};

static irqreturn_t frame_irq_handler(int irq, void *dev_id)
{
    struct game_dev *dev = dev_id;

    if (!(ioread32(dev->regs + REG_IRQ_ACK) & 1))
        return IRQ_NONE;

    iowrite32(1, dev->regs + REG_IRQ_ACK);   /* acquitter, comme edgecapture au TP3 */
    ioread32(dev->regs + REG_IRQ_ACK);       /* relire : l'ecriture est partie (irq niveau) */
    atomic_inc(&dev->frame);
    wake_up_interruptible(&dev->wq);
    return IRQ_HANDLED;
}

static int game_open(struct inode *i, struct file *f)
{
    struct game_dev *dev = container_of(f->private_data, struct game_dev, misc);
    struct game_file *gf = kzalloc(sizeof(*gf), GFP_KERNEL);

    if (!gf)
        return -ENOMEM;
    gf->dev = dev;
    gf->last_seen = atomic_read(&dev->frame);   /* le premier read() attend la frame suivante */
    f->private_data = gf;
    return 0;
}

static int game_release(struct inode *i, struct file *f)
{
    kfree(f->private_data);
    return 0;
}

static ssize_t game_read(struct file *f, char __user *buf, size_t len, loff_t *off)
{
    struct game_file *gf = f->private_data;
    struct game_dev *dev = gf->dev;
    u32 cur;

    if (len < sizeof(cur))
        return -EINVAL;

    if (atomic_read(&dev->frame) == gf->last_seen) {
        if (f->f_flags & O_NONBLOCK)
            return -EAGAIN;
        if (wait_event_interruptible(dev->wq, atomic_read(&dev->frame) != gf->last_seen))
            return -ERESTARTSYS;                 /* Ctrl-C pendant l'attente */
    }
    cur = atomic_read(&dev->frame);
    gf->last_seen = cur;
    return copy_to_user(buf, &cur, sizeof(cur)) ? -EFAULT : sizeof(cur);
}

/* pwrite(fd, buf, len, offset) : ecrit des mots de 32 bits dans l'IP */
static ssize_t game_write(struct file *f, const char __user *buf, size_t len, loff_t *off)
{
    struct game_file *gf = f->private_data;
    struct game_dev *dev = gf->dev;
    loff_t pos = *off;
    size_t i;

    if ((pos & 3) || (len & 3) || pos < 0 || pos + len > SPAN)
        return -EINVAL;
    if (pos < SPRITES_END && pos + len > SPRITES_END)
        return -EINVAL;                          /* pas a cheval sur les deux zones */
    if (pos >= SPRITES_END && (len != 4 || (pos != REG_COMMIT && pos != REG_BG)))
        return -EINVAL;                          /* zone de controle : COMMIT et BG seulement */

    for (i = 0; i < len; i += 4) {
        u32 v;
        if (get_user(v, (const u32 __user *)(buf + i)))
            return -EFAULT;
        iowrite32(v, dev->regs + pos + i);
    }
    *off = pos + len;
    return len;
}

static __poll_t game_poll(struct file *f, poll_table *wait)
{
    struct game_file *gf = f->private_data;

    poll_wait(f, &gf->dev->wq, wait);
    return (atomic_read(&gf->dev->frame) != gf->last_seen) ? EPOLLIN | EPOLLRDNORM : 0;
}

static const struct file_operations game_fops = {
    .owner   = THIS_MODULE,
    .open    = game_open,
    .release = game_release,
    .read    = game_read,
    .write   = game_write,
    .poll    = game_poll,
};

static int game_probe(struct platform_device *pdev)
{
    struct game_dev *dev;
    int irq, ret;

    dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
    if (!dev)
        return -ENOMEM;

    dev->regs = devm_platform_ioremap_resource(pdev, 0);
    if (IS_ERR(dev->regs))
        return PTR_ERR(dev->regs);

    irq = platform_get_irq(pdev, 0);
    if (irq < 0)
        return irq;

    init_waitqueue_head(&dev->wq);
    atomic_set(&dev->frame, 0);

    /* Etat connu : interruption desactivee et acquittee */
    iowrite32(0, dev->regs + REG_CTRL);
    iowrite32(1, dev->regs + REG_IRQ_ACK);

    ret = devm_request_irq(&pdev->dev, irq, frame_irq_handler, 0, dev_name(&pdev->dev), dev);
    if (ret)
        return ret;

    dev->misc.minor  = MISC_DYNAMIC_MINOR;
    dev->misc.name   = "game";
    dev->misc.fops   = &game_fops;
    dev->misc.parent = &pdev->dev;
    ret = misc_register(&dev->misc);
    if (ret)
        return ret;

    platform_set_drvdata(pdev, dev);

    /* Tout est pret : on active l'interruption frame dans l'IP */
    iowrite32(1, dev->regs + REG_CTRL);

    dev_info(&pdev->dev, "probe OK : /dev/game, irq %d\n", irq);
    return 0;
}

static void game_remove(struct platform_device *pdev)
{
    struct game_dev *dev = platform_get_drvdata(pdev);

    iowrite32(0, dev->regs + REG_CTRL);
    misc_deregister(&dev->misc);
    dev_info(&pdev->dev, "remove : %d frames\n", atomic_read(&dev->frame));
}

static const struct of_device_id game_dt_ids[] = {
    { .compatible = "nca,sprites" },
    { }
};
MODULE_DEVICE_TABLE(of, game_dt_ids);

static struct platform_driver game_platform = {
    .probe  = game_probe,
    .remove = game_remove,
    .driver = {
        .name = "game",
        .of_match_table = game_dt_ids,
    },
};
module_platform_driver(game_platform);
