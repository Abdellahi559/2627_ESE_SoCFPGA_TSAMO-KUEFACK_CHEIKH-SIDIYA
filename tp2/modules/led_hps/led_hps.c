#include <linux/module.h>   // MODULE_LICENSE, module_init, module_exit
#include <linux/init.h>     // __init, __exit
#include <linux/kernel.h>   // printk
#include <linux/io.h>       // ioremap, iounmap, ioread32, iowrite32

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Abdellahi");
MODULE_DESCRIPTION("Allume la LED HPS avec ioremap");

#define GPIO1_BASE   0xFF709000   // adresse physique du port B (gpio1)
#define GPIO1_SIZE   0x1000       // taille de la zone
#define DR_OFFSET    0x00         // registre de données
#define DDR_OFFSET   0x04         // registre de direction
#define LED_BIT      24           // broche de la LED

static void __iomem *gpio_base;   // adresse virtuelle donnée par ioremap

static int __init led_init(void)
{
    u32 val;

    /* 1. Transformer l'adresse physique en adresse virtuelle */
    gpio_base = ioremap(GPIO1_BASE, GPIO1_SIZE);
    if (!gpio_base) {
        printk(KERN_ERR "led_hps: erreur ioremap\n");
        return -ENOMEM;
    }

    /* 2. Mettre la broche 24 en sortie */
    val = ioread32(gpio_base + DDR_OFFSET);
    iowrite32(val | (1 << LED_BIT), gpio_base + DDR_OFFSET);

    /* 3. Allumer la LED : bit 24 à 1 */
    val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val | (1 << LED_BIT), gpio_base + DR_OFFSET);

    printk(KERN_INFO "led_hps: LED allumee\n");
    return 0;
}

static void __exit led_exit(void)
{
    u32 val;

    /* Éteindre la LED : bit 24 à 0 */
    val = ioread32(gpio_base + DR_OFFSET);
    iowrite32(val & ~(1 << LED_BIT), gpio_base + DR_OFFSET);

    /* Libérer le mapping */
    iounmap(gpio_base);

    printk(KERN_INFO "led_hps: LED eteinte\n");
}

module_init(led_init);
module_exit(led_exit);
