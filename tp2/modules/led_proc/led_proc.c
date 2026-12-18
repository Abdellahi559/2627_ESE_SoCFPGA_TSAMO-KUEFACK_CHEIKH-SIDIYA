#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>       // scnprintf, kstrtol
#include <linux/io.h>           // ioremap, ioread32, iowrite32
#include <linux/timer.h>        // timer_setup, mod_timer, timer_delete_sync
#include <linux/jiffies.h>      // jiffies, msecs_to_jiffies
#include <linux/proc_fs.h>      // proc_create, proc_remove, struct proc_ops
#include <linux/uaccess.h>      // copy_from_user
#include <linux/fs.h>           // simple_read_from_buffer
#include <linux/moduleparam.h>  // module_param

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Abdellahi");
MODULE_DESCRIPTION("LED HPS : clignotement avec periode reglable via /proc");

#define GPIO1_BASE   0xFF709000
#define GPIO1_SIZE   0x1000
#define DR_OFFSET    0x00
#define DDR_OFFSET   0x04
#define LED_BIT      24

/* ---- Paramètre du module : nom du fichier dans /proc (question 2) ---- */
static char *nom = "led_periode";
module_param(nom, charp, 0444);
MODULE_PARM_DESC(nom, "Nom du fichier dans /proc");

static void __iomem *gpio_base;
static struct timer_list led_timer;
static struct proc_dir_entry *proc_entry;
static long periode_ms = 500;           // période actuelle en ms

/* ---------------- Timer ---------------- */
static void led_timer_callback(struct timer_list *t)
{
    u32 val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val ^ (1 << LED_BIT), gpio_base + DR_OFFSET);

    mod_timer(&led_timer, jiffies + msecs_to_jiffies(periode_ms));
}

/* ---------------- read : cat /proc/<nom> (question 4) ---------------- */
static ssize_t led_proc_read(struct file *file, char __user *ubuf,
                             size_t count, loff_t *ppos)
{
    char buf[32];
    int len;

    /* Transformer l'entier en texte, ex : "500\n" */
    len = scnprintf(buf, sizeof(buf), "%ld\n", periode_ms);

    /* Copier le texte vers l'utilisateur (gère aussi la fin de fichier) */
    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

/* ---------------- write : echo 100 > /proc/<nom> (question 3) ---------------- */
static ssize_t led_proc_write(struct file *file, const char __user *ubuf,
                              size_t count, loff_t *ppos)
{
    char buf[16];
    long val;
    int ret;

    if (count >= sizeof(buf))
        return -EINVAL;                 // texte trop long

    /* Copier le texte de l'utilisateur dans le noyau */
    if (copy_from_user(buf, ubuf, count))
        return -EFAULT;
    buf[count] = '\0';                  // fin de chaîne

    /* Convertir le texte en entier (base 10) */
    ret = kstrtol(buf, 10, &val);
    if (ret)
        return ret;                     // ce n'est pas un nombre

    if (val < 10)
        return -EINVAL;                 // période trop petite

    periode_ms = val;
    printk(KERN_INFO "led_proc: nouvelle periode = %ld ms\n", periode_ms);

    return count;                       // on a tout lu
}

static const struct proc_ops led_proc_ops = {
    .proc_read  = led_proc_read,
    .proc_write = led_proc_write,
};

/* ---------------- Chargement ---------------- */
static int __init led_init(void)
{
    u32 val;

    gpio_base = ioremap(GPIO1_BASE, GPIO1_SIZE);
    if (!gpio_base)
        return -ENOMEM;

    val = ioread32(gpio_base + DDR_OFFSET);
    iowrite32(val | (1 << LED_BIT), gpio_base + DDR_OFFSET);

    /* Créer le fichier /proc/<nom>, lisible et modifiable (0666) (question 1) */
    proc_entry = proc_create(nom, 0666, NULL, &led_proc_ops);
    if (!proc_entry) {
        iounmap(gpio_base);
        return -ENOMEM;
    }

    timer_setup(&led_timer, led_timer_callback, 0);
    mod_timer(&led_timer, jiffies + msecs_to_jiffies(periode_ms));

    printk(KERN_INFO "led_proc: /proc/%s cree, periode %ld ms\n", nom, periode_ms);
    return 0;
}

/* ---------------- Déchargement ---------------- */
static void __exit led_exit(void)
{
    u32 val;

    proc_remove(proc_entry);            // 1. supprimer le fichier /proc
    timer_delete_sync(&led_timer);      // 2. arrêter le timer

    val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val & ~(1 << LED_BIT), gpio_base + DR_OFFSET);   // 3. éteindre

    iounmap(gpio_base);                 // 4. libérer le mapping
    printk(KERN_INFO "led_proc: arrete\n");
}

module_init(led_init);
module_exit(led_exit);
