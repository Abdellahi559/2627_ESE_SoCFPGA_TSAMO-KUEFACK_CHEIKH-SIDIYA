# TP1 : Mise en place du systeme
 
**Binome :** TSAMO-KUEFACK Florette / CHEIKH-SIDIYA Abdellahi
 
**Matiere :** SoC FPGA  ENSEA 3ESE, 2026-2027
 
---
 
## Introduction
 
L'objectif de ce premier TP est de construire un systeme Linux complet pour la carte DE10-Nano, qui embarque un SoC Cyclone V (processeur ARM Cortex-A9 + FPGA). Nous partons de zero : compiler le bootloader, le noyau, construire un systeme de fichiers Debian, puis assembler le tout sur une carte SD pour demarrer la carte.
 
---
 
## 1. Preparation
 
La premiere etape consiste a configurer la carte : tous les interrupteurs MSEL sont positionnes sur ON pour que le FPGA se configure depuis la carte SD au demarrage.
 
Nous avons ensuite installe les outils necessaires sur le PC (compilateurs, bibliotheques, `debootstrap`, `qemu-user-static`, `minicom`, etc.) et ajoute notre utilisateur au groupe `uucp` pour l'acces au port serie.
 
## 2. Cross-compilateur
 
La carte tourne sur processeur ARM alors que notre PC est en x86 : il faut donc un cross-compilateur. La toolchain ARM GNU a ete telechargee avec `wget`, puis extraite avec `tar -xvf`.
 
> **Q4  Que fait `wget` ?**
>
> `wget` est un utilitaire en ligne de commande qui telecharge des fichiers depuis le web via les protocoles HTTP, HTTPS ou FTP.
 
> **Q5   Que signifient les parametres `-xvf` de `tar` ?**
>
> - `-x` : extraire les fichiers de l'archive
> - `-v` : mode verbeux, affiche chaque fichier extrait
> - `-f` : indique que l'argument suivant est le fichier archive a traiter
 
Nous avons ensuite exporte la variable `CROSS_COMPILE` avec le chemin vers la toolchain.
 
> **Q6 Quel type d'objet est `CROSS_COMPILE` ? Pourquoi sa valeur finit-elle par un tiret `-` ?**
>
> `CROSS_COMPILE` est une variable d'environnement shell. Sa valeur se termine par un tiret car elle sert de prefixe aux noms des outils de la toolchain. Le Makefile concatene directement le nom de l'outil apres ce prefixe : par exemple `$(CROSS_COMPILE)gcc` produit le chemin complet vers le cross-compilateur. Le tiret fait la jonction entre le prefixe et le nom de l'outil.
 
Cet export doit etre repete a chaque ouverture de terminal.
 
## 3. Compilation de U-Boot
 
U-Boot est le bootloader : c'est le premier logiciel qui s'execute au demarrage et qui charge le noyau Linux.
 
Apres avoir clone le depot et selectionne la version `v2021.07`, nous avons effectue deux modifications avant la compilation :
 
- **Chargement du FPGA au boot :** le fichier `config_distro_bootcmd.h` a ete modifie pour que U-Boot programme automatiquement le FPGA avec `soc_system.rbf` au demarrage.
- **Adresse MAC fixe :** une adresse MAC a ete generee avec l'outil integre, puis inscrite  dans `socfpga_common.h`.
> **Q1  Quels seraient les risques d'une adresse MAC aleatoire a chaque boot ?**
>
> Le serveur DHCP attribuerait une IP differente a chaque demarrage, car le bail est associe a l'adresse MAC. Les reservations DHCP statiques, le filtrage MAC et les regles de pare-feu ne fonctionneraient plus. La carte deviendrait aussi difficile a identifier et a administrer sur le reseau.
 
La compilation produit le fichier `u-boot-with-spl.sfp`.
 
> **Q2  Que signifie `-j 8` ?**
>
> L'option `-j 8` indique a `make` de lancer jusqu'a 8 taches de compilation en parallele, ce qui exploite les processeurs multi-coeurs et reduit significativement le temps de compilation.
 
## 4. Compilation du noyau Linux
 
Le depot `linux-socfpga` a ete clone et la branche `socfpga-7.0` selectionnee. Apres chargement de la configuration par defaut (`socfpga_defconfig`), trois options ont ete modifiees dans `menuconfig` :
 
> **Q  Expliquez le role des 3 options modifiees.**
>
> 1. **Automatically append version information** (desactivee) : empeche l'ajout d'un suffixe de version a chaque compilation, ce qui forcerait sinon la recompilation inutile de tous les modules.
>
> 2. **Overlay filesystem support** (activee) : permet de superposer un systeme de fichiers en ecriture par-dessus un autre en lecture seule, utile pour des configurations temporaires ou des mises a jour.
>
> 3. **Userspace-driven configuration filesystem / ConfigFS** (activee) : fournit un systeme de fichiers virtuel pour configurer des objets noyau depuis l'espace utilisateur. Dans notre contexte SoC FPGA, c'est ce qui permet de charger des bitstreams FPGA et des Device Tree Overlays.
 
Le noyau a ensuite ete compile avec `make ARCH=arm -j 8`.
 
## 5. Construction du systeme de fichiers Debian
 
Cette etape consiste a creer un mini-systeme Debian pour la carte.
 
### Debootstrap
 
> **Q  Qu'est-ce que Debian ? Qu'est-ce que trixie ?**
>
> Debian est une distribution GNU/Linux libre, reconnue pour sa stabilite et la richesse de ses depots de paquets. Elle sert de base a de nombreuses autres distributions (Ubuntu, Raspberry Pi OS, etc.). Trixie est le nom de code de Debian 13, la branche "testing" au moment du TP.
 
> **Q  Que fait `debootstrap` ?**
>
> `debootstrap` installe un systeme Debian minimal dans un repertoire cible. L'operation se deroule en deux etapes :
> - Premiere etape (`--foreign`) : telecharge et decompresse les paquets `.deb` depuis les depots, sans les configurer (necessaire quand l'architecture cible differe de l'hote).
> - Seconde etape : configure les paquets telecharges. Elle s'execute dans un `chroot` car les binaires sont en architecture ARM.
 
La premiere etape a ete lancee avec `debootstrap --arch=armhf --foreign trixie rootfs`. La seconde etape s'execute dans un chroot, en passant par QEMU sur les machines EOS pour emuler l'architecture ARM.
 
> **Q  Quel est le role de `chroot` ?**
>
> `chroot` (change root) modifie la racine apparente du systeme de fichiers pour le processus lance. Cela permet d'executer des commandes dans le contexte du rootfs ARM de maniere isolee, comme si l'on etait directement sur le systeme cible.
 
### Configuration
 
Une fois dans le chroot, le systeme a ete configure :
 
- Installation de `vim` et definition du mot de passe root
- Choix du hostname : `de10-ft`
- Edition de `/etc/fstab`
> **Q  Quel est le role de `fstab` ?**
>
> Le fichier `/etc/fstab` (file systems table) definit les systemes de fichiers montes automatiquement au demarrage. Pour chaque entree, il precise le peripherique source, le point de montage, le type de systeme de fichiers et les options de montage.
 
- Activation de la console serie (`serial-getty@ttyS0`)
- Configuration de la locale `en_US.UTF-8`
> **Q  Qu'est-ce qu'une locale ?**
>
> Une locale est un ensemble de parametres regionaux qui definissent la langue d'affichage, l'encodage des caracteres, le format des dates, des nombres et de la monnaie.
 
- Mise en place du reseau en DHCP sur l'interface `end0`
- Installation du serveur SSH (avec `PermitRootLogin yes`)
- Installation de `haveged`, `net-tools`, `build-essential` et `device-tree-compiler`
Apres nettoyage, le rootfs a ete archive en `rootfs.tar.bz2`.
 
## 6. Creation de l'image SD
 
Une image disque de 2 Go a ete creee avec `dd`, puis attachee a un peripherique virtuel via `losetup`. Le partitionnement avec `fdisk` suit ce schema :
 
| Partition | Taille    | Type  | Format | Contenu                       |
|-----------|-----------|-------|--------|-------------------------------|
| p3        | 1 Mo      | `a2`  | brut   | U-Boot SPL                    |
| p1        | 254 Mo    | `b`   | FAT32  | zImage, DTB, extlinux.conf    |
| p2        | ~1.7 Go   | `83`  | ext4   | Systeme de fichiers Debian    |
 
> **Q  Qu'est-ce qu'une partition ?**
>
> Une partition est une division logique d'un support de stockage. Chacune possede son propre systeme de fichiers et se comporte comme un volume independant. La table de partitions (ici de type MBR) decrit l'emplacement et la taille de chaque partition sur le support.
 
Les donnees ont ensuite ete ecrites :
 
- **Partition 3 :** copie brute de `u-boot-with-spl.sfp` avec `dd`
- **Partition 1 :** copie du noyau (`zImage`), du Device Tree (`.dtb`) et du fichier `extlinux/extlinux.conf` qui indique a U-Boot comment demarrer Linux
- **Partition 2 :** extraction du `rootfs.tar.bz2`
L'image a finalement ete flashee sur la carte SD physique avec `dd`.
 
> **Q   Qu'est-ce qu'une image ?**
>
> Une image disque est un fichier contenant la copie octet par octet d'un support de stockage : table de partitions, systemes de fichiers et donnees. Elle peut etre ecrite directement sur un support physique avec `dd`, reproduisant ainsi la structure a l'identique.
 
Le peripherique cible a ete verifie avec `lsblk` avant le `dd` pour eviter d'ecraser le disque systeme.
 
## 7. Test sur la carte
