-- sprites_avalon.vhd
-- IP sprites : 64 rectangles de couleur unie, ecrits par le HPS (Avalon, 50 MHz),
-- dessines par le FPGA a partir des x/y du generateur video (horloge pixel).
--
-- Plan memoire (adresses en octets, bus Avalon en mots de 32 bits) :
--   0x000 + 16*n : sprite n (n = 0..63)
--      +0x0 : Y(31..16) | X(15..0)      coin haut-gauche
--      +0x4 : H(31..16) | W(15..0)      taille (W=0 ou H=0 : invisible)
--      +0x8 : couleur RGB (23..0)
--      +0xC : reserve
--   0x400 CTRL     : bit0 = activation de l'interruption frame
--   0x404 IRQ_ACK  : lecture bit0 = interruption en attente ; ecrire 1 = acquitter
--   0x408 COMMIT   : ecrire 1 = appliquer les sprites au prochain blanking
--                    lecture bit0 = commit en attente
--   0x40C FRAME    : compteur de frames (lecture)
--   0x410 BG_COLOR : couleur de fond (23..0)
-- Priorite : le sprite de plus petit numero est dessine devant.
-- Latence cote pixel : 3 cycles (PIXEL_LATENCY = 3 dans hdmi_generator).

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity sprites_avalon is
    port (
        -- Domaine processeur (50 MHz)
        clk           : in  std_logic;
        reset_n       : in  std_logic;
        avs_address   : in  std_logic_vector(8 downto 0);   -- 512 mots = 2 Ko
        avs_read      : in  std_logic;
        avs_readdata  : out std_logic_vector(31 downto 0);
        avs_write     : in  std_logic;
        avs_writedata : in  std_logic_vector(31 downto 0);
        irq           : out std_logic;

        -- Domaine pixel (74,25 MHz), conduit vers hdmi_top
        pix_clk       : in  std_logic;
        pix_reset_n   : in  std_logic;
        pix_x         : in  std_logic_vector(10 downto 0);
        pix_y         : in  std_logic_vector(9 downto 0);
        pix_active    : in  std_logic;
        pix_new_frame : in  std_logic;
        pix_rgb       : out std_logic_vector(23 downto 0)
    );
end entity;

architecture rtl of sprites_avalon is

    constant N  : positive := 64;   -- nombre de sprites
    constant NG : positive := 8;    -- groupes pour la priorite (8 x 8)
    constant GS : positive := 8;    -- sprites par groupe

    subtype u16   is unsigned(15 downto 0);
    subtype u17   is unsigned(16 downto 0);
    subtype rgb_t is std_logic_vector(23 downto 0);
    type u16_arr  is array (0 to N - 1)  of u16;
    type u17_arr  is array (0 to N - 1)  of u17;
    type rgb_arr  is array (0 to N - 1)  of rgb_t;
    type rgb_garr is array (0 to NG - 1) of rgb_t;

    ---------------- Domaine processeur : copie de travail ----------------
    signal sh_x, sh_y, sh_w, sh_h : u16_arr;
    signal sh_col     : rgb_arr;
    signal sh_bg      : rgb_t;
    signal irq_en     : std_logic;
    signal irq_pend   : std_logic;
    signal frame_cnt  : unsigned(31 downto 0);
    signal commit_tog : std_logic;                 -- bascule a chaque COMMIT
    signal ack_s0, ack_s1         : std_logic;     -- synchro du retour de copie
    signal frm_s0, frm_s1, frm_s2 : std_logic;     -- synchro de l'impulsion frame

    ---------------- Domaine pixel : registres d'affichage ----------------
    signal act_x0, act_y0 : u16_arr;               -- coin haut-gauche
    signal act_x1, act_y1 : u17_arr;               -- coin bas-droit (exclu) = x+w, y+h
    signal act_col        : rgb_arr;
    signal act_bg         : rgb_t;
    signal req_s0, req_s1 : std_logic;             -- synchro de commit_tog
    signal copied_tog     : std_logic;             -- dernier commit applique
    signal frame_tog      : std_logic;             -- bascule a chaque nouvelle frame

    -- Pipeline de rendu
    signal hit            : std_logic_vector(N - 1 downto 0);
    signal ghit           : std_logic_vector(NG - 1 downto 0);
    signal gcol           : rgb_garr;
    signal act_d1, act_d2 : std_logic;

begin

    ----------------------------------------------------------------------
    -- 1. Interface Avalon (50 MHz) : ecriture/lecture des registres,
    --    COMMIT et interruption
    ----------------------------------------------------------------------
    process (clk, reset_n)
        variable idx : integer range 0 to N - 1;
    begin
        if reset_n = '0' then
            for i in 0 to N - 1 loop
                sh_x(i) <= (others => '0');  sh_y(i) <= (others => '0');
                sh_w(i) <= (others => '0');  sh_h(i) <= (others => '0');
                sh_col(i) <= (others => '0');
            end loop;
            sh_bg        <= (others => '0');
            irq_en       <= '0';
            irq_pend     <= '0';
            frame_cnt    <= (others => '0');
            commit_tog   <= '0';
            ack_s0 <= '0'; ack_s1 <= '0';
            frm_s0 <= '0'; frm_s1 <= '0'; frm_s2 <= '0';
            avs_readdata <= (others => '0');

        elsif rising_edge(clk) then
            idx := to_integer(unsigned(avs_address(7 downto 2)));

            -- Ecriture
            if avs_write = '1' then
                if avs_address(8) = '0' then               -- zone sprites
                    case avs_address(1 downto 0) is
                        when "00" =>
                            sh_x(idx) <= unsigned(avs_writedata(15 downto 0));
                            sh_y(idx) <= unsigned(avs_writedata(31 downto 16));
                        when "01" =>
                            sh_w(idx) <= unsigned(avs_writedata(15 downto 0));
                            sh_h(idx) <= unsigned(avs_writedata(31 downto 16));
                        when "10" =>
                            sh_col(idx) <= avs_writedata(23 downto 0);
                        when others => null;
                    end case;
                else                                       -- registres de controle
                    case avs_address(7 downto 0) is
                        when x"00" => irq_en <= avs_writedata(0);
                        when x"01" => if avs_writedata(0) = '1' then irq_pend <= '0'; end if;
                        when x"02" => if avs_writedata(0) = '1' then commit_tog <= not commit_tog; end if;
                        when x"04" => sh_bg <= avs_writedata(23 downto 0);
                        when others => null;
                    end case;
                end if;
            end if;

            -- Retour de la copie (domaine pixel -> 50 MHz)
            ack_s0 <= copied_tog;
            ack_s1 <= ack_s0;

            -- Nouvelle frame (domaine pixel -> 50 MHz) : place APRES l'ecriture,
            -- pour qu'une frame qui arrive pendant un acquittement ne soit pas perdue
            frm_s0 <= frame_tog;
            frm_s1 <= frm_s0;
            frm_s2 <= frm_s1;
            if frm_s2 /= frm_s1 then
                irq_pend  <= '1';
                frame_cnt <= frame_cnt + 1;
            end if;

            -- Lecture (donnee disponible au cycle suivant : readLatency = 1)
            avs_readdata <= (others => '0');
            if avs_address(8) = '0' then
                case avs_address(1 downto 0) is
                    when "00" => avs_readdata <= std_logic_vector(sh_y(idx)) & std_logic_vector(sh_x(idx));
                    when "01" => avs_readdata <= std_logic_vector(sh_h(idx)) & std_logic_vector(sh_w(idx));
                    when "10" => avs_readdata <= x"00" & sh_col(idx);
                    when others => null;
                end case;
            else
                case avs_address(7 downto 0) is
                    when x"00" => avs_readdata(0) <= irq_en;
                    when x"01" => avs_readdata(0) <= irq_pend;
                    when x"02" => avs_readdata(0) <= commit_tog xor ack_s1;   -- commit en attente
                    when x"03" => avs_readdata <= std_logic_vector(frame_cnt);
                    when x"04" => avs_readdata <= x"00" & sh_bg;
                    when others => null;
                end case;
            end if;
        end if;
    end process;

    irq <= irq_pend and irq_en;

    ----------------------------------------------------------------------
    -- 2. Copie au blanking + 3. Rendu (domaine pixel)
    ----------------------------------------------------------------------
    process (pix_clk, pix_reset_n)
        variable c : rgb_t;
    begin
        if pix_reset_n = '0' then
            req_s0 <= '0'; req_s1 <= '0';
            copied_tog <= '0';
            frame_tog  <= '0';
            for i in 0 to N - 1 loop
                act_x0(i) <= (others => '0');  act_y0(i) <= (others => '0');
                act_x1(i) <= (others => '0');  act_y1(i) <= (others => '0');
                act_col(i) <= (others => '0');
            end loop;
            act_bg  <= (others => '0');
            hit     <= (others => '0');
            ghit    <= (others => '0');
            for g in 0 to NG - 1 loop
                gcol(g) <= (others => '0');
            end loop;
            act_d1  <= '0';
            act_d2  <= '0';
            pix_rgb <= (others => '0');

        elsif rising_edge(pix_clk) then
            -- Synchro de la demande de COMMIT (50 MHz -> pixel)
            req_s0 <= commit_tog;
            req_s1 <= req_s0;

            -- 2. Au debut du blanking vertical : signal frame + copie si COMMIT
            if pix_new_frame = '1' then
                frame_tog <= not frame_tog;
                if req_s1 /= copied_tog then
                    for i in 0 to N - 1 loop
                        act_x0(i)  <= sh_x(i);
                        act_y0(i)  <= sh_y(i);
                        act_x1(i)  <= resize(sh_x(i), 17) + resize(sh_w(i), 17);
                        act_y1(i)  <= resize(sh_y(i), 17) + resize(sh_h(i), 17);
                        act_col(i) <= sh_col(i);
                    end loop;
                    act_bg     <= sh_bg;
                    copied_tog <= req_s1;
                end if;
            end if;

            -- 3a. Etage 1 : chaque sprite teste si le pixel (x,y) est dedans
            for i in 0 to N - 1 loop
                if  unsigned(pix_x) >= act_x0(i) and resize(unsigned(pix_x), 17) < act_x1(i)
                and unsigned(pix_y) >= act_y0(i) and resize(unsigned(pix_y), 17) < act_y1(i) then
                    hit(i) <= '1';
                else
                    hit(i) <= '0';
                end if;
            end loop;
            act_d1 <= pix_active;

            -- 3b. Etage 2 : dans chaque groupe de 8, le plus petit numero gagne
            for g in 0 to NG - 1 loop
                ghit(g) <= '0';
                gcol(g) <= (others => '0');
                for k in GS - 1 downto 0 loop
                    if hit(g * GS + k) = '1' then
                        ghit(g) <= '1';
                        gcol(g) <= act_col(g * GS + k);
                    end if;
                end loop;
            end loop;
            act_d2 <= act_d1;

            -- 3c. Etage 3 : entre les 8 groupes, le plus petit gagne ; sinon le fond
            c := act_bg;
            for g in NG - 1 downto 0 loop
                if ghit(g) = '1' then
                    c := gcol(g);
                end if;
            end loop;
            if act_d2 = '1' then
                pix_rgb <= c;
            else
                pix_rgb <= (others => '0');
            end if;
        end if;
    end process;

end architecture;
