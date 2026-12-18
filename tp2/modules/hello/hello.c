#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Abdellahi");
MODULE_DESCRIPTION("Module simple");

/* Appelée quand on charge le module (insmod) */
static int __init hello_init(void)
{
    printk(KERN_INFO "Hello world !\n");
    return 0;
}

/* Appelée quand on retire le module (rmmod) */
static void __exit hello_exit(void)
{
    printk(KERN_INFO "Bye bye...\n");
}

module_init(hello_init);
module_exit(hello_exit);
