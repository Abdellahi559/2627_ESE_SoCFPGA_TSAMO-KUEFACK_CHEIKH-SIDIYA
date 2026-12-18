-- hdmi_top.vhd
-- Controleur HDMI : PLL 74,25 MHz + config I2C de l'ADV7513 + timings 720p.
-- La couleur des pixels est calculee par l'IP sprites (dans le systeme Qsys) :
-- hdmi_top lui fournit l'horloge pixel et x/y, et recoit la couleur (rgb_in).
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity hdmi_top is
    port (
        clk_50       : in    std_logic;
        reset_n      : in    std_logic;

        hdmi_tx_int  : in    std_logic;
        hdmi_i2c_scl : inout std_logic;
        hdmi_i2c_sda : inout std_logic;
        hdmi_tx_clk  : out   std_logic;
        hdmi_tx_d    : out   std_logic_vector(23 downto 0);
        hdmi_tx_de   : out   std_logic;
        hdmi_tx_hs   : out   std_logic;
        hdmi_tx_vs   : out   std_logic;

        -- Vers / depuis l'IP sprites (domaine pixel)
        pix_clk      : out   std_logic;
        pix_reset_n  : out   std_logic;
        pix_x        : out   std_logic_vector(10 downto 0);
        pix_y        : out   std_logic_vector(9 downto 0);
        pix_active   : out   std_logic;
        new_frame    : out   std_logic;
        rgb_in       : in    std_logic_vector(23 downto 0)
    );
end entity;

architecture rtl of hdmi_top is

    component pll_hdmi is
        port (
            refclk   : in  std_logic;
            rst      : in  std_logic;
            outclk_0 : out std_logic;
            locked   : out std_logic
        );
    end component;

    constant H_ACTIVE : positive := 1280;
    constant V_ACTIVE : positive := 720;

    signal clk_pixel : std_logic;
    signal pll_locked : std_logic;
    signal pll_rst   : std_logic;
    signal rst_pix_n : std_logic;
    signal x         : natural range 0 to H_ACTIVE - 1;
    signal y         : natural range 0 to V_ACTIVE - 1;

begin

    pll_rst <= not reset_n;

    pll : pll_hdmi
        port map (refclk => clk_50, rst => pll_rst,
                  outclk_0 => clk_pixel, locked => pll_locked);

    rst_pix_n <= reset_n and pll_locked;

    config : entity work.adv7513_config
        generic map (CLK_FREQ => 50_000_000, VIC => 4)
        port map (clk => clk_50, reset_n => reset_n,
                  hdmi_tx_int => hdmi_tx_int, ready => open,
                  i2c_scl => hdmi_i2c_scl, i2c_sda => hdmi_i2c_sda);

    -- PIXEL_LATENCY = 3 : l'IP sprites met 3 cycles pour calculer la couleur
    timings : entity work.hdmi_generator
        generic map (PIXEL_LATENCY => 3)
        port map (clk => clk_pixel, reset_n => rst_pix_n,
                  o_x => x, o_y => y, o_active => pix_active,
                  o_new_frame => new_frame,
                  o_hs => hdmi_tx_hs, o_vs => hdmi_tx_vs, o_de => hdmi_tx_de);

    -- Conversion natural -> std_logic_vector pour l'IP sprites
    pix_x <= std_logic_vector(to_unsigned(x, 11));
    pix_y <= std_logic_vector(to_unsigned(y, 10));

    pix_clk     <= clk_pixel;
    pix_reset_n <= rst_pix_n;

    hdmi_tx_d   <= rgb_in;
    hdmi_tx_clk <= not clk_pixel;

end architecture;
