// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/mod_devicetable.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/uaccess.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ENSEA");
MODULE_DESCRIPTION("Lecture des encodeurs de la carte TELECRAN");

#define ENC_DELTA 0x0    /* seul registre : delta signe, remis a zero a la lecture */

/* Une structure par encodeur : aucune variable globale */
struct encoder_dev {
    void __iomem *regs;
    struct miscdevice misc;
};

static int encoder_open(struct inode *inode, struct file *f)
{
    /* misc_open a mis &misc dans private_data : on remonte a notre structure */
    struct encoder_dev *dev = container_of(f->private_data, struct encoder_dev, misc);

    f->private_data = dev;
    return 0;
}

static ssize_t encoder_read(struct file *f, char __user *buf, size_t len, loff_t *off)
{
    struct encoder_dev *dev = f->private_data;
    s32 delta;

    if (len < sizeof(delta))
        return -EINVAL;

    /* La lecture du registre renvoie le delta ET le remet a zero dans le FPGA */
    delta = (s32)ioread32(dev->regs + ENC_DELTA);

    if (copy_to_user(buf, &delta, sizeof(delta)))
        return -EFAULT;

    return sizeof(delta);
}

static const struct file_operations encoder_fops = {
    .owner = THIS_MODULE,
    .open  = encoder_open,
    .read  = encoder_read,
};

static int encoder_probe(struct platform_device *pdev)
{
    struct encoder_dev *dev;
    const char *name;
    int ret;

    dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
    if (!dev)
        return -ENOMEM;

    /* Registres : propriete "reg" du device tree */
    dev->regs = devm_platform_ioremap_resource(pdev, 0);
    if (IS_ERR(dev->regs))
        return PTR_ERR(dev->regs);

    /* Nom du fichier /dev : propriete "label" du device tree */
    if (of_property_read_string(pdev->dev.of_node, "label", &name))
        name = dev_name(&pdev->dev);

    /* Vide le delta accumule avant le chargement du driver */
    ioread32(dev->regs + ENC_DELTA);

    dev->misc.minor  = MISC_DYNAMIC_MINOR;
    dev->misc.name   = name;
    dev->misc.fops   = &encoder_fops;
    dev->misc.parent = &pdev->dev;

    ret = misc_register(&dev->misc);
    if (ret) {
        dev_err(&pdev->dev, "misc_register a echoue (%d)\n", ret);
        return ret;
    }

    platform_set_drvdata(pdev, dev);
    dev_info(&pdev->dev, "probe OK : /dev/%s\n", name);
    return 0;
}

static void encoder_remove(struct platform_device *pdev)
{
    struct encoder_dev *dev = platform_get_drvdata(pdev);

    misc_deregister(&dev->misc);
    dev_info(&pdev->dev, "remove : /dev/%s supprime\n", dev->misc.name);
}

static const struct of_device_id encoder_dt_ids[] = {
    { .compatible = "nca,encoder" },
    { /* fin de table */ }
};
MODULE_DEVICE_TABLE(of, encoder_dt_ids);

static struct platform_driver encoder_platform = {
    .probe  = encoder_probe,
    .remove = encoder_remove,
    .driver = {
        .name = "encoder",
        .of_match_table = encoder_dt_ids,
    },
};

module_platform_driver(encoder_platform);
