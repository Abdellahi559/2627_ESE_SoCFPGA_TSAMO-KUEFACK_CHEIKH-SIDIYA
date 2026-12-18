#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/io.h>        // ioremap, iounmap, ioread32, iowrite32
#include <linux/timer.h>     // timer_setup, mod_timer, timer_delete_sync
#include <linux/jiffies.h>   // jiffies, msecs_to_jiffies

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Abdellahi");
MODULE_DESCRIPTION("Clignotement de la LED HPS avec un timer");

#define GPIO1_BASE   0xFF709000
#define GPIO1_SIZE   0x1000
#define DR_OFFSET    0x00
#define DDR_OFFSET   0x04
#define LED_BIT      24

#define PERIODE_MS   500

static void __iomem *gpio_base;
static struct timer_list led_timer;

/* Fonction appelée à chaque fois que le timer expire */
static void led_timer_callback(struct timer_list *t)
{
    u32 val;

    /* Inverser le bit 24 (allumée <-> éteinte) */
    val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val ^ (1 << LED_BIT), gpio_base + DR_OFFSET);

    /* Relancer le timer pour dans PERIODE_MS millisecondes */
    mod_timer(&led_timer, jiffies + msecs_to_jiffies(PERIODE_MS));
}

static int __init led_init(void)
{
    u32 val;

    gpio_base = ioremap(GPIO1_BASE, GPIO1_SIZE);
    if (!gpio_base) {
        printk(KERN_ERR "led_timer: erreur ioremap\n");
        return -ENOMEM;
    }

    /* Broche 24 en sortie */
    val = ioread32(gpio_base + DDR_OFFSET);
    iowrite32(val | (1 << LED_BIT), gpio_base + DDR_OFFSET);

    /* Préparer le timer et le lancer une première fois */
    timer_setup(&led_timer, led_timer_callback, 0);
    mod_timer(&led_timer, jiffies + msecs_to_jiffies(PERIODE_MS));

    printk(KERN_INFO "led_timer: clignotement demarre (%d ms)\n", PERIODE_MS);
    return 0;
}

static void __exit led_exit(void)
{
    u32 val;

    /* IMPORTANT : supprimer le timer AVANT de libérer la mémoire */
    timer_delete_sync(&led_timer);

    /* Éteindre la LED */
    val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val & ~(1 << LED_BIT), gpio_base + DR_OFFSET);

    iounmap(gpio_base);
    printk(KERN_INFO "led_timer: arrete\n");
}

module_init(led_init);
module_exit(led_exit);
