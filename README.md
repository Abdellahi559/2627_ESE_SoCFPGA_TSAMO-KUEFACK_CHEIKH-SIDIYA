# 2627_ESE_SoCFPGA -- TSAMO-KUEFACK / CHEIKH SIDIYA

Compte-rendu des TP **SoC FPGA** (ENSEA, 3e annee ESE) sur carte **Terasic DE10-Nano** (Cyclone V SoC : FPGA + processeur ARM Cortex-A9 double coeur, appele HPS).

Encadrant : Prof. PAPAZOUGOULOU

Sujets : [lfiack/ENSEA](https://github.com/lfiack/ENSEA_3ESE_socfpga_public)

## Sommaire

1. [TP1 : Mise en place du systeme Linux](#tp1--mise-en-place-du-systeme-linux)
2. [TP2 : Communication HPS -- FPGA et modules noyau](#tp2--communication-hps----fpga-et-modules-noyau)
3. [TP3 : Interruptions](#tp3--interruptions)
4. [TP4 : Projet de synthese -- casse-brique a deux joueurs](#tp4--projet-de-synthese----casse-brique-a-deux-joueurs)
5. [Difficultes rencontrees et solutions](#difficultes-rencontrees-et-solutions)
6. [Organisation du depot](#organisation-du-depot)

---

## TP1 : Mise en place du systeme Linux

L'objectif de ce premier TP est de construire de zero un systeme Linux complet pour la DE10-Nano : le bootloader (U-Boot), le noyau Linux, un systeme de fichiers Debian, puis la carte SD bootable.

### 1. Configuration de la carte

On a commence par regler les interrupteurs **MSEL** sur `ON`. Ils selectionnent le mode de configuration de la FPGA : ici **FPP x16** (Fast Passive Parallel 16 bits), ce qui permet au HPS (U-Boot) de programmer la FPGA au demarrage.

> Consequence importante : en FPP x16, la Cyclone V **n'accepte pas** de fichier `.rbf` compresse (voir [Difficultes](#difficultes-rencontrees-et-solutions)).

### 2. Outils

Les PC de l'ecole (salle C106, Ubuntu) disposent deja des outils necessaires. Nous avons utilise la toolchain ARM fournie (`arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-linux-gnueabihf`) :

```bash
export CROSS_COMPILE=/home/tp-soc-fgpa/emb/arm-gnu-toolchain-15.2.rel1-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-
export ARCH=arm
```

Ces deux lignes ont ete ajoutees dans `~/.bashrc` pour ne pas avoir a les retaper a chaque nouveau terminal.

**Questions**

**Q1. Que fait `wget` ?**
`wget` telecharge un fichier depuis une URL (HTTP, HTTPS ou FTP), directement en ligne de commande, sans navigateur.

**Q2. Que signifient les options `-xvf` de `tar` ?**
`-x` extrait l'archive, `-v` active le mode verbeux (affiche chaque fichier extrait) et `-f` indique que le nom de l'archive suit l'option.

**Q3. Quel type d'objet est `CROSS_COMPILE`, et pourquoi sa valeur se termine-t-elle par `-` ?**
C'est une variable d'environnement du shell. Son contenu est un prefixe : les Makefiles de U-Boot et de Linux ajoutent derriere le nom de l'outil (`gcc`, `ld`, `objcopy`...). Par exemple, `${CROSS_COMPILE}gcc` donne `.../arm-none-linux-gnueabihf-gcc`. Sans le `-` final, on obtiendrait `...gnueabihfgcc`, qui n'existe pas.

### 3. U-Boot (bootloader)

On a clone le depot U-Boot et selectionne la version v2021.07 :

```bash
git clone https://github.com/u-boot/u-boot.git && cd u-boot
git checkout v2021.07
```

Deux fichiers ont ete modifies :

1. `include/config_distro_bootcmd.h` : au demarrage, U-Boot execute `u-boot.scr` s'il existe sur la partition FAT ; sinon, il charge `soc_system.rbf` en memoire a l'adresse `0x2000000` et programme la FPGA avec `fpga load`.
2. `include/configs/socfpga_common.h` : on a ajoute une adresse MAC fixe (`ethaddr=...`) dans `CONFIG_EXTRA_ENV_SETTINGS`, generee avec `tools/gen_eth_addr`. L'adresse MAC de notre carte (interface `end0`) est `12:99:0f:b2:e1:e7`.

Ensuite, nous avons compile :

```bash
make ARCH=arm socfpga_de10_nano_defconfig
make ARCH=arm -j 8
```

Le resultat est `u-boot-with-spl.sfp` : le SPL (Secondary Program Loader, qui initialise la DDR) suivi de U-Boot.

**Questions**

**Q4. Quels sont les risques d'une adresse MAC aleatoire a chaque demarrage ?**
Le serveur DHCP voit un "nouvel" appareil a chaque fois, donc l'adresse IP change, ce qui casse les connexions SSH et les scripts. Les tables ARP des equipements reseau se remplissent d'entrees inutiles. Le filtrage par adresse MAC devient impossible, et deux cartes pourraient, par malchance, tirer la meme adresse.

**Q5. Que signifie `-j 8` ?**
`make` lance jusqu'a 8 compilations en parallele, une par coeur du processeur, ce qui reduit beaucoup le temps de compilation.

### 4. Noyau Linux

On a clone le noyau Linux pour SoCFPGA et selectionne la branche `socfpga-7.0` :

```bash
git clone https://github.com/altera-opensource/linux-socfpga.git && cd linux-socfpga
git checkout socfpga-7.0
make ARCH=arm socfpga_defconfig
make ARCH=arm menuconfig
make ARCH=arm -j 8
```

Trois options ont ete modifiees dans `menuconfig` :

| Option | Role |
|---|---|
| *General setup -> Automatically append version information to the version string* (desactivee) | Sans elle, la version du noyau est simplement `7.0.0+`, sans suffixe tire de git. Les modules compiles plus tard auront la meme chaine de version que le noyau (*vermagic*), meme si le depot change. |
| *File systems -> Overlay filesystem support* (activee) | OverlayFS superpose deux systemes de fichiers : une couche en lecture seule et une couche modifiable. On peut ainsi modifier des fichiers sans toucher a l'original (utile pour les conteneurs ou un systeme en lecture seule). |
| *File systems -> Pseudo filesystems -> Userspace-driven configuration filesystem* (configfs, activee) | configfs permet de creer et configurer des objets du noyau depuis l'espace utilisateur, en creant des dossiers et en ecrivant dans des fichiers. On s'en sert par exemple pour les device tree overlays ou pour les gadgets USB. |

La compilation produit `arch/arm/boot/zImage` (noyau compresse) et les device trees dans `arch/arm/boot/dts/intel/socfpga/`.

### 5. Systeme de fichiers Debian (rootfs)

Nous avons construit un systeme Debian minimal avec `debootstrap` :

```bash
sudo debootstrap --arch=armhf --foreign trixie rootfs
sudo chroot rootfs
/debootstrap/debootstrap --second-stage
```

Dans le `chroot`, on a configure : `vim`, `/etc/hostname` (`de10-tc`), le mot de passe root, `/etc/fstab` (`/tmp` en tmpfs et `/dev/mmcblk0p2` pour la racine), la console serie (`systemctl enable serial-getty@ttyS0.service`), les locales (`en_US.UTF-8`), le reseau (`/etc/network/interfaces` : `lo` + `end0` en DHCP), `openssh-server` avec `PermitRootLogin yes`, `haveged`, `net-tools`, `build-essential` et `device-tree-compiler`. Pour finir : `apt clean`, puis creation de l'archive `rootfs.tar.bz2` (183 Mo).

**Questions**

**Q6. Qu'est-ce que Debian ? Qu'est-ce que `trixie` ?**
Debian est une distribution Linux libre et communautaire, l'une des plus anciennes, connue pour sa stabilite et son gestionnaire de paquets `apt`. `trixie` est le nom de code de Debian 13 (chaque version porte le nom d'un personnage de *Toy Story*).

**Q7. Quel est le role de `chroot` ?**
Il lance un shell dont la racine `/` est un autre dossier (ici `rootfs/`). Les commandes tapees agissent sur le systeme Debian en construction, comme si on avait demarre dessus. Sur le PC x86, les binaires ARM du rootfs sont executes grace a l'emulateur `qemu-user-static`.

**Q8. Que fait `debootstrap` ?**
Il construit un systeme Debian minimal dans un dossier, en telechargeant et en installant les paquets de base. Avec `--foreign`, le premier etage telecharge et decompresse les paquets ; le second etage (`--second-stage`), lance dans le `chroot`, execute leurs scripts d'installation pour l'architecture cible (ARM).

**Q9. Quel est le role de `fstab` ?**
`/etc/fstab` liste les systemes de fichiers a monter au demarrage : quel peripherique, a quel endroit, avec quel type et quelles options. Ici : la partition `/dev/mmcblk0p2` montee en `/`, et `/tmp` en memoire vive (tmpfs).

**Q10. Qu'est-ce qu'une locale ?**
C'est l'ensemble des reglages regionaux d'un systeme : langue des messages, encodage des caracteres (UTF-8), format des dates, des nombres et de la monnaie. Exemple : `en_US.UTF-8`.

### 6. Carte SD

On a cree une image de 2 Go avec `dd`, puis partitionnee avec `fdisk` :

| Partition | Taille | Type | Contenu |
|---|---|---|---|
| p3 | 1 Mo | `a2` (Altera) | SPL + U-Boot (`u-boot-with-spl.sfp`, ecrit avec `dd`) |
| p1 | 254 Mo | `b` (FAT32) | `zImage`, `socfpga_cyclone5_de0_nano_soc.dtb`, `extlinux/extlinux.conf`, `soc_system.rbf` |
| p2 | le reste | Linux (ext4) | rootfs Debian |

Au demarrage, la ROM du processeur cherche la partition de type `a2` pour y trouver le SPL.

**Questions**

**Q11. Qu'est-ce qu'une partition ?**
Une zone independante d'un disque, decrite dans la table de partitions (debut, taille, type). Chaque partition peut avoir son propre systeme de fichiers (FAT32, ext4...) ou, comme p3, contenir des donnees brutes.

**Q12. Qu'est-ce qu'une image ?**
Un fichier qui contient la copie exacte, octet par octet, d'un disque entier : table de partitions et contenu de chaque partition. On la prepare sur le PC (via un *loop device*), puis on la copie sur la vraie carte SD avec `dd`.

### 7. Test sur la carte

On a branche la carte en serie (`minicom -D /dev/ttyUSB0 -b 115200`), et apres login `root`, on a teste le reseau puis compile un programme "hello, world" directement sur la carte (gcc est installe grace a `build-essential`) :

![Hello world sur la carte](images/hello_world.png)

![Acces a Internet depuis la carte](images/con_internet.png)

La carte obtient une adresse IP par DHCP sur `end0` et repond au `ping` de `8.8.8.8`.

---

## TP2 : Communication HPS -- FPGA et modules noyau

### 1. IP `custom_leds` et acces depuis Linux par `/dev/mem`

On a ajoute une IP Avalon `custom_leds` (fichier `ip/custom_leds/custom_leds.vhd`) au GHRD (Golden Hardware Reference Design) dans Platform Designer, sur le pont Lightweight HPS->FPGA, a l'adresse `0x0000`. Dans le top-level Verilog, nous avons commente la connexion de `led_pio` et l'avons remplacee par celle de notre IP :

```verilog
//.led_pio_external_connection_export(fpga_led_internal),
.custom_leds_0_leds_new_signal(fpga_led_internal),
```

`fpga_led_internal` pilote `LED[7:1]`. La `LED[0]`, elle, est pilotee par un compteur dans le top-level (`led_level`, horloge 50 MHz), qui la fait clignoter en continu.

Le `.sof` a ete converti en `.rbf` (Raw Binary File, mode Passive Parallel x16, sans compression) puis copie sur la partition FAT sous le nom `soc_system.rbf`, que U-Boot charge au demarrage :

![Conversion du .sof en .rbf](images/convert_rbf.png)

Un programme utilisateur (`blink_leds.c`) projette en memoire (`mmap` de `/dev/mem`) le pont Lightweight (`0xFF200000`) et ecrit dans le registre de l'IP. Le fichier `hps_0.h`, genere par `sopc-create-header-files`, donne l'adresse de l'IP dans le pont (`CUSTOM_LEDS_0_BASE 0x0`).

### 2. Device tree de l'IP

On a ajoute les lignes suivantes dans `custom_leds_hw.tcl`, pour que les outils sachent decrire l'IP dans un device tree :

```tcl
set_module_assignment embeddedsw.dts.vendor "nca"
set_module_assignment embeddedsw.dts.compatible "nca,custom-leds"
set_module_assignment embeddedsw.dts.group "leds"
```

`sopc2dts` genere `soc_system.dts`, ou l'IP apparait avec `reg = <0x00000001 0x00000000 0x00000008>`. Le `1` designe le pont Lightweight. Le noeud du pont contient les `ranges` qui traduisent ces adresses en adresses vues par le processeur : `1:0x0` devient `0xff200000`.

![Traduction d'adresses par les ranges du pont](images/ranges_bridge.png)

Les adresses des IP vues par l'ARM, obtenues avec `sopc-create-header-files --output-dir qsys_headers` :

| IP | Base | Taille |
|---|---|---|
| `custom_leds_0` | `0xff200000` | 8 |
| `sysid_qsys` | `0xff201000` | 8 |
| `jtag_uart` | `0xff202000` | 8 |
| `led_pio` | `0xff203000` | 16 |
| `dipsw_pio` | `0xff204000` | 16 |
| `button_pio` | `0xff205000` | 16 |
| `ILC` | `0xff230000` | 256 |

Nous avons ensuite decrit l'IP dans le device tree de la carte (`socfpga_cyclone5_de0_nano_soc.dts`), avec l'adresse vue par le processeur :

```dts
/ {
    soc {
        custom_leds_0: leds@ff200000 {
            compatible = "nca,custom-leds";
            reg = <0xff200000 0x8>;
        };
    };
};
```

On n'ecrit pas ce noeud dans `socfpga.dtsi`, partage par toutes les cartes SoCFPGA, car l'IP n'existe que dans notre design FPGA. Le noeud `soc` existe deja dans `socfpga.dtsi` : le compilateur de device tree fusionne les deux declarations.

### 3. Driver `custom_leds`

Le driver `driver_leds.ko` est un `platform_driver` dont la table `of_match_table` contient `"nca,custom-leds"`. Le noyau appelle sa fonction `probe` quand il trouve le noeud dans le device tree. Le driver cree le fichier `/dev/custom_leds` :

![Chargement du driver](images/driver.png)

![Device, driver et fichier /dev](images/driver2.png)

![Test du driver](images/test_driver.png)

On observe qu'ecrire une valeur dans `/dev/custom_leds` allume les LEDs correspondantes ; la lire renvoie la valeur courante (`0xAA`, puis `85` -> `0x55`).

> La premiere tentative de chargement a echoue avec `version magic ... should be ... RANDSTRUCT_...` : le module avait ete compile avec une configuration du noyau differente de celle du noyau qui tourne sur la carte. Voir [Difficultes](#difficultes-rencontrees-et-solutions).

### 4. Modules noyau

**Module "hello"** : on a d'abord ecrit un premier module simple, qui affiche un message au chargement (`insmod`) et au dechargement (`rmmod`).

![Module hello](images/module_hello.png)

**Module `led_hps`** : ce module pilote directement la LED du HPS (`HPS_LED`, broche GPIO53). Cette LED est reliee au controleur GPIO `gpio1` du HPS, decrit dans `socfpga.dtsi` a l'adresse `0xff709000` :

![Controleur GPIO1 du HPS dans le device tree](images/adresse.png)

Avant de charger le module, on retire le controle de la LED au driver LED de Linux (`echo none > /sys/class/leds/hps_led0/trigger`). On constate que la LED s'allume au chargement et s'eteint au dechargement :

![Module led_hps](images/acces_led.png)

**Module `led_timer`** : nous avons ensuite ajoute un timer noyau pour faire clignoter la LED (periode de 500 ms) :

![Module led_timer](images/ajout_timer.png)

**Module `led_proc`** : enfin, on a ajoute un parametre de module (`nom=ma_led`, nom du fichier cree) et un fichier `/proc/ma_led` pour lire et modifier la periode de clignotement depuis l'espace utilisateur. On observe qu'une valeur non numerique est refusee (`Invalid argument`) :

![Modification de la periode par /proc](images/modification_periode.png)

---

## TP3 : Interruptions

L'objectif de ce TP est d'ecrire un module noyau qui compte les appuis sur les boutons KEY0 et KEY1 de la carte, en utilisant une interruption, et qui affiche le compteur dans `dmesg`.

### 1. Le materiel

Le chemin d'une interruption depuis le bouton jusqu'au handler du module est le suivant :

```
bouton (KEY0/KEY1) -> debounce (anti-rebond 1 ms) -> button_pio (registre edgecapture)
                   -> ligne IRQ -> f2h_irq0[1] -> GIC du HPS (SPI 41) -> handler du module
```

Les registres du PIO Avalon `button_pio` sont :

| Offset | Registre | Role |
|---|---|---|
| `0x0` | `data` | etat actuel des boutons (actifs a l'etat bas) |
| `0x4` | `direction` | inutilise (entree seule) |
| `0x8` | `interruptmask` | 1 = interruption du bouton activee |
| `0xC` | `edgecapture` | passe a 1 sur un front ; ecrire 1 le remet a 0 |

Voici le noeud `button_pio` tel qu'il apparait dans `soc_system.dts` :

![Noeud button_pio](images/interruption.png)

**Questions**

**Q1. Quelle est l'adresse et le numero d'interruption de `button_pio` ?**
`reg = <0x00000001 0x00005000 0x00000010>` : pont Lightweight, decalage `0x5000`, taille 16 octets, soit l'adresse `0xFF205000` pour le processeur. `interrupts = <0 41 1>` : interruption SPI n41.

**Q2. A quoi est connectee la sortie `irq` de `button_pio` dans Platform Designer ?**
A l'entree `f2h_irq0` du HPS, avec le numero d'IRQ 1, d'ou 40 + 1 = 41. Elle est aussi reliee a l'ILC (Interrupt Latency Counter), qui ne fait que relayer les interruptions. Sur le meme bus : `dipsw_pio` = IRQ 0 (SPI 40), `jtag_uart` = IRQ 2 (SPI 42).

### 2. Device tree

On a ajoute le noeud suivant dans le device tree de la carte :

```dts
button_counter: buttons@ff205000 {
    compatible = "nca,button-counter";
    reg = <0xff205000 0x10>;
    interrupts = <0 41 4>;
};
```

**Q3. Que representent les valeurs de `reg` ?**
L'adresse du premier registre (`0xff205000`) et la taille de la zone (`0x10`). Dans `soc_system.dts`, la meme IP est decrite par `<1 0x5000 0x10>` : l'ecriture est differente, mais c'est la meme adresse physique, grace aux `ranges` du pont (`1:0` -> `0xff200000`).

**Q4. Que signifie `interrupts = <0 41 4>` ?**
`0` = interruption SPI (de peripherique), `41` = numero dans la famille SPI, `4` = declenchement sur niveau haut. La sortie du PIO reste a 1 tant que `edgecapture` n'est pas acquitte : c'est bien un niveau, et pas un front (`1`), contrairement a ce que propose `sopc2dts`.

**Q5. Pourquoi ne pas utiliser `altr,pio-1.0` dans `compatible` ?**
Cette chaine est deja dans la table du driver `gpio-altera` (`drivers/gpio/gpio-altera.c`), compile dans le noyau. C'est lui qui prendrait le materiel, et notre module ne serait jamais appele. Avec notre propre chaine `nca,button-counter`, c'est notre driver qui est lie.

Apres redemarrage avec le nouveau `.dtb`, on voit que le device existe, mais aucun driver n'y est lie (pas de lien `driver`), et l'interruption n'apparait pas encore dans `/proc/interrupts` :

![Device cree, pas encore de driver](images/interruption2.png)

### 3. Le module `button_counter`

Le fonctionnement du module est le suivant :

- `probe` : recupere les registres (`devm_platform_ioremap_resource`) et l'interruption (`platform_get_irq`), met le materiel dans un etat connu (masque a 0, `edgecapture` acquitte), enregistre le handler (`devm_request_irq`), et seulement ensuite active les interruptions (`interruptmask = 0x3`).
- Handler : lit `edgecapture`, l'acquitte en y ecrivant la meme valeur, incremente le compteur et l'affiche avec `pr_info`.
- `remove` : coupe les interruptions dans le PIO et affiche le compteur final.

Apres chargement, le module est lie a l'IP. L'interruption est enregistree : `irq 49` est le numero interne a Linux, et `GIC-0 73` le numero materiel (SPI 41 + 32), en mode `Level` :

![Module button_counter charge](images/interruption3.png)

**Questions**

**Q6. Le compteur du module et `/proc/interrupts` sont-ils identiques ?**
En general, oui. `/proc/interrupts` compte toutes les interruptions recues ; le module ne compte que celles ou `edgecapture` contient un bit de bouton (`IRQ_HANDLED`). Une difference viendrait d'appels du handler qui renvoient `IRQ_NONE`.

**Q7. Un appui fait monter le compteur de plus de 1 : pourquoi ? Comment y remedier ?**
A cause des rebonds mecaniques : en se fermant, le contact s'ouvre et se ferme plusieurs fois pendant quelques millisecondes, ce qui produit plusieurs fronts. En materiel : un filtre RC avec un trigger de Schmitt, ou un anti-rebond dans la FPGA. Le GHRD en contient deja un (`debounce`, 1 ms, entre `KEY` et `button_pio`). En logiciel : ignorer les interruptions qui arrivent moins de ~20 ms apres la precedente (avec `jiffies` ou `ktime_get()`), ou desactiver l'interruption et la reactiver avec un timer.

**Q8. Que se passerait-il si le handler n'acquittait pas `edgecapture` ?**
La ligne d'interruption (un niveau) resterait active : des la sortie du handler, l'interruption se redeclencherait, en boucle. Le processeur ne ferait plus que ca, et la carte se figerait (*interrupt storm*).

**Q9. Pourquoi le numero 41 n'apparait-il pas dans le code ? Que changer si l'IP etait sur l'IRQ n3 ?**
Le driver ne connait pas le numero : `platform_get_irq()` le lit dans la propriete `interrupts` du device tree. Pour l'IRQ n3, il suffirait de mettre `interrupts = <0 43 4>` (40 + 3) dans le device tree, et de recompiler le `.dtb`. Le driver ne change pas : c'est tout l'interet de separer la description du materiel et le code.

**Q10. Pourquoi afficher le compteur dans `remove` plutot que dans `exit` ?**
Le compteur est dans la structure du peripherique, allouee avec `devm_kzalloc` : elle n'existe que pendant la vie du lien driver/device, et elle est liberee automatiquement juste apres `remove`. La fonction `exit` du module n'a pas acces au peripherique (`pdev`), et un meme driver peut gerer plusieurs peripheriques, chacun avec son compteur. Avec `module_platform_driver`, `exit` desenregistre le driver, ce qui declenche `remove` pour chaque peripherique.

---

## TP4 : Projet de synthese -- casse-brique a deux joueurs

L'objectif de ce dernier TP est de realiser un jeu video de type casse-brique a deux joueurs, pilote par les deux encodeurs rotatifs de la carte d'extension TELECRAN, avec affichage sur la sortie HDMI.

Le projet est une copie du GHRD (`~/emb/TP4_GHRD`), pour garder intact le design des TP precedents.

### Architecture generale

```
            +---------------- HPS (ARM, Linux) ----------------+
            |  jeu (espace utilisateur)                         |
            |   read(/dev/game) -> read(/dev/encoderN) -> calcul |
            |   -> pwrite(sprites) -> COMMIT                     |
            |  drivers : encoder.ko, game.ko                    |
            +---------------+----------------------^------------+
                 pont Lightweight (Avalon, 50 MHz)  | f2h_irq0[3]
      +--------------------+---------------+       | (interruption frame)
      v                    v               v       |
 encoder_left        encoder_right     IP sprites --+
 0xff206000          0xff207000        0xff208000
      ^                    ^               | x, y ^   | RGB
 LEFT_A/B            RIGHT_A/B             |      |   v
 (TELECRAN)          (TELECRAN)        hdmi_top : PLL 74,25 MHz, timings 720p,
                                       config I2C ADV7513 --> sortie HDMI
```

| IP | Adresse (ARM) | Taille | IRQ |
|---|---|---|---|
| `custom_leds_0` | `0xff200000` | 8 | -- |
| `encoder_left` | `0xff206000` | 4 | -- |
| `encoder_right` | `0xff207000` | 4 | -- |
| `sprite_avalon_0` | `0xff208000` | 2 Ko | `f2h_irq0[3]` -> SPI 43 |

### Etape 1 : lecture des encodeurs

**L'IP `encoder_avalon` (fournie).** Les signaux A et B de l'encodeur passent par une double bascule de synchronisation et un anti-rebond de 1 ms. Chaque transition A/B ajoute +/-1 a un compteur `delta`, selon le sens de rotation. L'IP n'a qu'un registre de 32 bits, en lecture seule : il renvoie le `delta` signe accumule depuis la lecture precedente, puis le remet a zero.

**Integration :** on a cree le composant avec le Component Editor (interfaces `clock`, `reset`, Avalon slave `read`/`readdata`, conduit `enc_a`/`enc_b`). Deux instances ont ete ajoutees : `encoder_left` (`0x6000`) et `encoder_right` (`0x7000`), sur `mm_bridge_0.m0`. Dans le top-level, nous avons ajoute 4 nouvelles entrees `LEFT_A`, `LEFT_B`, `RIGHT_A`, `RIGHT_B`, affectees dans le `.qsf` aux broches de l'annexe du sujet (`AF27`, `AF28`, `AA26`, `AA13`), en 3,3 V LVTTL avec resistance de tirage interne.

**Device tree :** deux noeuds avec le meme `compatible`, et une propriete `label` qui donne le nom du fichier dans `/dev` :

```dts
encoder_left: encoder@ff206000 {
    compatible = "nca,encoder";
    reg = <0xff206000 0x4>;
    label = "encoder0";
};
encoder_right: encoder@ff207000 {
    compatible = "nca,encoder";
    reg = <0xff207000 0x4>;
    label = "encoder1";
};
```

**Driver `encoder.ko`** : un seul `platform_driver`, dont le `probe` est appele deux fois (une fois par noeud). Pour eviter tout probleme de reentrance, il n'y a aucune variable globale : chaque `probe` alloue sa propre structure (`devm_kzalloc`), avec ses registres et son `miscdevice`, nomme d'apres le `label`. Un `read()` renvoie le `delta` sous forme d'entier signe de 4 octets.

![Deux probes : /dev/encoder0 et /dev/encoder1](images/tp4_encodeur.png)

![Lecture des deux encodeurs depuis un programme](images/test_lecture_encodeurs.png)

On observe que le driver ne contient ni adresse, ni nom, ni numero d'encodeur : il pourrait gerer 3 ou 10 encodeurs sans changer une ligne de code.

### Etape 2 : controleur HDMI en stand-alone

Nous avons mis en place la chaine HDMI complete :

- **PLL** (`pll_hdmi`, PLL Intel FPGA IP) : 50 MHz -> 74,242424 MHz. Le mode entier de la PLL ne peut pas faire exactement 74,25 MHz (le plus proche est 50 x 49 / 33). L'ecart (0,01 %) est tres inferieur a la tolerance HDMI (+/-0,5 %) : l'image est a 59,99 Hz au lieu de 60 Hz. Le mode Fractional-N donnerait la valeur exacte.
- **Configuration I2C** : `adv7513_config` (fourni, utilisant `i2c_write3`) ecrit 32 registres dans le transmetteur HDMI ADV7513 au demarrage : entree RGB 24 bits, synchros separees, mode HDMI, VIC 4 (720p60). Il recommence si l'ADV7513 leve son interruption (cable rebranche).
- **Timings** : `hdmi_generator` (fourni) parcourt la trame 1650 x 750 (dont 1280 x 720 visibles) et donne x, y, `active`, `hs`, `vs`, `de` et `new_frame` (debut du blanking vertical).
- **Mire** : un process VHDL calcule une couleur a partir de (x, y) : cadre blanc d'un pixel, 8 barres de couleur en haut, et en bas un degrade R = x mod 256, G = y mod 256 (d'ou les blocs qui se repetent tous les 256 pixels).

L'ensemble est regroupe dans `hdl/hdmi_top.vhd` et instancie dans le top-level. L'horloge envoyee a l'ADV7513 est inversee, pour qu'il echantillonne les donnees au milieu de chaque pixel.

![Mire HDMI (capture de la sortie HDMI)](images/ecran_mire.png)

### Etape 3 : IP sprites (ecrite par nous)

Fichier : `ip/sprites/sprites_avalon.vhd`. Nous avons ecrit une IP capable de dessiner jusqu'a 64 rectangles de couleur unie. Ils sont ecrits par le HPS (domaine 50 MHz) et lus par l'affichage avec les x/y du generateur video (domaine 74,25 MHz).

**Plan memoire (2 Ko)**

| Adresse | Contenu |
|---|---|
| `0x000 + 16*n` | sprite n (n = 0...63) : `+0x0` Y(31..16) \| X(15..0) ; `+0x4` H(31..16) \| W(15..0) ; `+0x8` couleur RGB (23..0) ; `+0xC` reserve |
| `0x400` `CTRL` | bit 0 : activation de l'interruption frame |
| `0x404` `IRQ_ACK` | lecture : interruption en attente ; ecrire 1 : acquitter |
| `0x408` `COMMIT` | ecrire 1 : appliquer les sprites au prochain blanking ; lecture : commit en attente |
| `0x40C` `FRAME` | compteur de frames |
| `0x410` `BG_COLOR` | couleur de fond |

64 sprites x 16 octets = 1 Ko d'espace adressable, dont 704 octets reellement utilises (64 x (4 + 4 + 3)). Un sprite de largeur ou de hauteur nulle est invisible. En cas de chevauchement, le sprite de plus petit numero est dessine devant.

**Deux domaines d'horloge.** Si l'affichage lisait les registres pendant que le processeur les modifie, l'image serait coupee en deux (*tearing*). L'IP a donc deux jeux de registres :
1. le processeur ecrit dans une copie de travail (50 MHz) ;
2. il ecrit `COMMIT`, ce qui fait basculer un signal (`commit_tog`). Ce signal passe dans le domaine pixel par deux bascules de synchronisation (contre la metastabilite) ;
3. au debut du blanking vertical (`new_frame`), si un commit est en attente, l'IP copie tout dans les registres d'affichage, et calcule au passage les coins bas-droits (x + w, y + h). Un signal de retour (`copied_tog`), resynchronise a 50 MHz, indique que la copie est faite.

L'interruption de frame suit le chemin inverse : `new_frame` fait basculer `frame_tog`, resynchronise a 50 MHz par 3 bascules ; un changement met `IRQ_ACK` a 1 et incremente `FRAME`. La sortie `irq` est un niveau (`irq_pend ET irq_en`), maintenu jusqu'a l'acquittement.

Dans le `.sdc`, les deux horloges sont declarees asynchrones, pour que Quartus ne verifie pas les chemins proteges par les synchroniseurs :

```tcl
set_clock_groups -asynchronous \
    -group [get_clocks {FPGA_CLK1_50}] \
    -group [get_clocks {*hdmi_inst|pll|*}]
```

**Rendu en pipeline (3 cycles).** Les 64 sprites testent en parallele si le pixel (x, y) est dans leur rectangle. Dans chaque groupe de 8, le sprite de plus petit numero gagne. Entre les 8 groupes, le plus petit gagne ; sinon, on prend la couleur de fond. Une chaine de 64 tests a la suite serait trop lente pour 74,25 MHz, d'ou le decoupage en 8 x 8. La latence totale est de 3 cycles : `hdmi_generator` est configure avec `PIXEL_LATENCY => 3`, pour que `hs`, `vs` et `de` restent alignes avec la couleur.

**Integration :** le composant `sprite_avalon` dispose d'un Avalon slave (adresse 9 bits, `readLatency = 1`, `readWaitTime = 0`), d'une interface `irq`, et d'un conduit `video` (`pix_clk`, `pix_reset_n`, `pix_x`, `pix_y`, `pix_active`, `pix_new_frame`, `pix_rgb`). Il est place a l'adresse `0x8000` sur `mm_bridge_0.m0`, avec l'interruption n3 sur `f2h_irq0`. `hdmi_top.vhd` ne calcule plus la mire : il fournit l'horloge pixel et x/y a l'IP, et envoie sa couleur a l'ADV7513.

**Resultats de compilation :** 11 901 ALM (28 % de la FPGA) et 17 860 registres ; toutes les marges de timing sont positives (pire *slack* : 0,076 ns).

**Device tree et driver `game.ko` :**

```dts
sprites: video@ff208000 {
    compatible = "nca,sprites";
    reg = <0xff208000 0x800>;
    interrupts = <0 43 4>;   /* f2h_irq0 n3 : 40 + 3 = 43, niveau haut */
};
```

Le driver cree `/dev/game` (code de l'annexe 1 du sujet). Le handler acquitte (`IRQ_ACK`), relit le registre pour etre sur que l'ecriture est partie avant de quitter le handler (interruption de niveau), incremente un compteur `atomic_t` et reveille la file d'attente. `read()` dort (`wait_event_interruptible`) jusqu'a la frame suivante et renvoie son numero. Un `last_seen` est garde par descripteur ouvert (structure allouee dans `open()`), pour que deux lecteurs ne se volent pas les frames. Le premier `read()` apres `open()` attend la frame suivante. `O_NONBLOCK` renvoie `-EAGAIN`, et `poll()` permet d'integrer `/dev/game` dans une boucle d'evenements. `write()` / `pwrite()` ecrit des mots de 32 bits dans l'IP : sprites (`0x000`-`0x3FF`), `COMMIT` (`0x408`) et couleur de fond (`0x410`).

### Etape 4 : le jeu

Chaque joueur a une raquette verticale (gauche ou droite), deplacee avec son encodeur. Un mur de 20 briques se trouve au centre. La balle rebondit sur les bords, les raquettes (l'angle depend de l'endroit ou elle touche) et les briques (qu'elle detruit). Si la balle sort d'un cote, l'autre joueur marque un point (petits carres en haut). Le premier a 10 points gagne. Le mur reapparait quand toutes les briques sont cassees.

On utilise 43 sprites sur 64 : 0 = balle, 1 et 2 = raquettes, 3-22 = briques, 23-42 = points.

La boucle principale d'une frame fonctionne ainsi :

```c
while (running) {
    read(fg, &frame, 4);                 /* dort jusqu'au prochain blanking */
    read(fl, &dl, 4); read(fr, &dr, 4);  /* deltas des deux encodeurs */
    /* deplacement des raquettes, de la balle, collisions, score */
    pwrite(fg, spr, 1024, 0x000);        /* les 64 sprites en une ecriture */
    pwrite(fg, &one, 4, 0x408);          /* COMMIT : applique au blanking suivant */
}
```

Le programme compte aussi les frames manquees (saut dans les numeros de frame), ce qui permet de verifier que la boucle tient les 60 images par seconde.

![Le jeu en cours de partie](images/jeu.png)

---

## Difficultes rencontrees et solutions

| Probleme | Cause | Solution |
|---|---|---|
| `cc1: bad value 'generic-armv7-a' for '-mtune='` a la compilation de U-Boot | `CROSS_COMPILE` non defini (ou efface par `sudo`) : le `gcc` du PC (x86) etait utilise | Definir `CROSS_COMPILE` et compiler sans `sudo` |
| `C compiler '...arm-none-linux-gnueabihf-gcc' not found` | Mauvais chemin dans `CROSS_COMPILE` | Retrouver la toolchain avec `find`, corriger le chemin, l'ajouter dans `~/.bashrc` |
| Rien dans minicom au demarrage de la carte | La partition 3 (U-Boot) de la carte SD etait vide | `dd` de `u-boot-with-spl.sfp` vers la partition 3, verifie avec `hexdump` (signature `AS01` de la Cyclone V) |
| Hostname `localhost` au lieu de `de10-tc` | Le nom avait ete ecrit dans un fichier `/etc/de10-tc` au lieu de `/etc/hostname` | Ecrire `de10-tc` dans `/etc/hostname` |
| La LED0 ne clignote pas, le chenillard reste | Le `.rbf` n'avait pas le nom `soc_system.rbf` attendu par U-Boot | Renommer le fichier |
| LEDs tres faiblement allumees, FPGA non configuree | `.rbf` cree avec compression, refusee en mode FPP x16 (MSEL) | Recreer le `.rbf` sans compression (`quartus_cpf -c ... soc_system.rbf`) |
| `blink_leds: Exec format error` | Programme compile pour x86 (`CROSS_COMPILE` vide) | Recompiler avec le compilateur croise (ou directement sur la carte avec `gcc`) |
| `version magic ... should be ... RANDSTRUCT_...` a l'`insmod` | La config du noyau du PC avait ete modifiee par un `olddefconfig` lance sans `CROSS_COMPILE` : le Kconfig testait le `gcc` du PC, incapable de faire les GCC plugins ARM, et desactivait `RANDSTRUCT` | Recuperer la config exacte du noyau de la carte (`zcat /proc/config.gz`), puis `olddefconfig` et `modules_prepare` avec `CROSS_COMPILE`, et recompiler le module avec `ARCH=arm` |
| Encodeurs : le registre vaut toujours 0 | Le Component Editor avait mis `readWaitTime = 1` : la lecture durait 2 cycles, et l'IP remettait le `delta` a zero des le premier | `readWaitTime = 0` dans `encoder_avalon_hw.tcl`, puis regeneration et recompilation |
| Ligne corrompue dans le `.qsf` | Le fichier ne se terminait pas par un retour a la ligne, et `echo >>` a colle deux commandes | Corriger la ligne, ajouter un retour a la ligne final |
| Chevauchement d'adresses dans Platform Designer | L'adresse de `custom_leds_0` (cadenas ouvert) a ete deplacee automatiquement | Remettre `0x0` et fermer les cadenas de toutes les adresses |
| `/dev/ttyUSB0` absent | Cable branche sur le port USB Blaster au lieu du port UART | Brancher le cable sur le mini-USB UART, a cote du port Ethernet |

---

## Organisation du depot

```
.
+-- README.md                   ce compte-rendu
+-- images/                     captures d'ecran
+-- binaires/                   fichiers pre-compiles pour la carte SD
|   +-- soc_system.rbf              bitstream FPGA (TP2/TP4)
|   +-- socfpga_cyclone5_de0_nano_soc.dtb
+-- device_tree/
|   +-- socfpga_cyclone5_de0_nano_soc.dts   device tree de la carte (source)
+-- tp1/                        mise en place du systeme Linux
|   +-- hello.c                     programme de test
|   +-- extlinux.conf               configuration du bootloader
|   +-- u-boot.config, u-boot.patch
|   +-- linux.config
|   +-- rootfs-etc/                 fichiers de configuration du rootfs
|       +-- fstab, hostname
|       +-- network/interfaces
|       +-- ssh/sshd_config
+-- tp2/                        communication HPS-FPGA et modules noyau
|   +-- user/                       programmes utilisateur (blink_leds, clignot_led)
|   +-- modules/                    modules noyau (hello, led_hps, led_timer, led_proc)
|   +-- driver_leds/                driver platform custom_leds
|   +-- fpga/                       IP custom_leds, top-level, device tree, qsys
+-- tp3/                        interruptions
|   +-- button_counter.c, Makefile
+-- tp4/                        projet de synthese (casse-brique)
    +-- fpga/                       encoder_avalon, sprites_avalon, hdmi_top,
    |                               PLL, *_hw.tcl, soc_system.qsys, top-level, .qsf, .sdc
    +-- driver/                     encoder.c, game.c, Makefile
    +-- user/                       enc_read.c, sprite_test.c, game.c
```
