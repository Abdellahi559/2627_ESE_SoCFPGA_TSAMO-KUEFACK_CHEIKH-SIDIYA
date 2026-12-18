-- i2c_write3.vhd
-- Maître I2C minimal : une seule transaction, une écriture de 3 octets
--     START | adresse esclave (+W) | registre | donnée | STOP
-- C'est tout ce dont on a besoin pour configurer l'ADV7513.
--
-- Utilisation : mettre `frame` = adresse & registre & donnée, lever `start`
-- pendant un cycle. `busy` est à '1' pendant la transaction ; `done` pulse un
-- cycle à la fin, `nack` est alors valide ('1' = un octet n'a pas été acquitté,
-- la transaction est interrompue par un STOP).
--
-- SCL et SDA sont en drain ouvert (tirés à '0' ou laissés en 'Z') : les
-- résistances de rappel sont sur la carte. Chaque bit I2C dure 4 "ticks" (quarts
-- de période de SCL) : SDA ne change que quand SCL est bas.

library ieee;
use ieee.std_logic_1164.all;

entity i2c_write3 is
    generic (
        CLK_FREQ : positive := 50_000_000;
        I2C_FREQ : positive := 100_000
    );
    port (
        clk     : in    std_logic;
        reset_n : in    std_logic;

        start   : in    std_logic;
        frame   : in    std_logic_vector(23 downto 0);
        busy    : out   std_logic;
        done    : out   std_logic;
        nack    : out   std_logic;

        i2c_scl : inout std_logic;
        i2c_sda : inout std_logic
    );
end entity;

architecture rtl of i2c_write3 is

    constant QDIV : positive := CLK_FREQ / (4 * I2C_FREQ);

    type state_t is (IDLE, START_A, START_B, BIT_ST, STOP0, STOP1, STOP2, STOP3);
    signal state : state_t;

    signal tick_cnt : natural range 0 to QDIV - 1;
    signal tick     : std_logic;

    signal ph       : natural range 0 to 3;      -- quart de période dans le bit
    signal bitcnt   : natural range 0 to 8;      -- 0..7 : bits, 8 : acquittement
    signal bytecnt  : natural range 0 to 2;
    signal sh       : std_logic_vector(7 downto 0);
    signal frame_r  : std_logic_vector(23 downto 0);

    signal scl_lo   : std_logic;   -- '1' = SCL tiré à 0
    signal sda_lo   : std_logic;   -- '1' = SDA tiré à 0
    signal ack_bad  : std_logic;
    signal nack_i   : std_logic;
    signal busy_i   : std_logic;

begin

    i2c_scl <= '0' when scl_lo = '1' else 'Z';
    i2c_sda <= '0' when sda_lo = '1' else 'Z';
    busy    <= busy_i;

    -- Un tick tous les QDIV cycles
    process (clk, reset_n)
    begin
        if reset_n = '0' then
            tick_cnt <= 0;
            tick     <= '0';
        elsif rising_edge(clk) then
            if tick_cnt = QDIV - 1 then
                tick_cnt <= 0;
                tick     <= '1';
            else
                tick_cnt <= tick_cnt + 1;
                tick     <= '0';
            end if;
        end if;
    end process;

    process (clk, reset_n)
    begin
        if reset_n = '0' then
            state   <= IDLE;
            scl_lo  <= '0';
            sda_lo  <= '0';
            busy_i  <= '0';
            done    <= '0';
            nack    <= '0';
            nack_i  <= '0';
            ack_bad <= '0';
            ph      <= 0;
            bitcnt  <= 0;
            bytecnt <= 0;
            sh      <= (others => '0');
            frame_r <= (others => '0');
        elsif rising_edge(clk) then
            done <= '0';

            case state is

                when IDLE =>
                    if start = '1' then
                        frame_r <= frame;
                        busy_i  <= '1';
                        state   <= START_A;
                    end if;

                -- Condition START : SDA tombe pendant que SCL est haut
                when START_A =>
                    if tick = '1' then
                        sda_lo <= '1';
                        state  <= START_B;
                    end if;

                when START_B =>
                    if tick = '1' then
                        scl_lo  <= '1';
                        sh      <= frame_r(23 downto 16);
                        bytecnt <= 0;
                        bitcnt  <= 0;
                        ph      <= 0;
                        state   <= BIT_ST;
                    end if;

                -- Un bit (ou l'acquittement) = 4 ticks
                when BIT_ST =>
                    if tick = '1' then
                        case ph is
                            when 0 =>                       -- SCL bas : on place SDA
                                if bitcnt < 8 then
                                    sda_lo <= not sh(7);
                                else
                                    sda_lo <= '0';          -- on libère SDA pour l'ACK
                                end if;
                                ph <= 1;
                            when 1 =>                       -- SCL monte
                                scl_lo <= '0';
                                ph <= 2;
                            when 2 =>                       -- SCL haut : on échantillonne
                                if bitcnt = 8 then
                                    if i2c_sda = '0' then
                                        ack_bad <= '0';
                                    else
                                        ack_bad <= '1';
                                    end if;
                                end if;
                                ph <= 3;
                            when 3 =>                       -- SCL descend
                                scl_lo <= '1';
                                ph <= 0;
                                if bitcnt < 8 then
                                    sh     <= sh(6 downto 0) & '0';
                                    bitcnt <= bitcnt + 1;
                                else
                                    bitcnt <= 0;
                                    if ack_bad = '1' then
                                        nack_i <= '1';
                                        state  <= STOP0;
                                    elsif bytecnt = 2 then
                                        nack_i <= '0';
                                        state  <= STOP0;
                                    else
                                        bytecnt <= bytecnt + 1;
                                        if bytecnt = 0 then
                                            sh <= frame_r(15 downto 8);
                                        else
                                            sh <= frame_r(7 downto 0);
                                        end if;
                                    end if;
                                end if;
                        end case;
                    end if;

                -- Condition STOP : SDA monte pendant que SCL est haut
                when STOP0 =>
                    if tick = '1' then
                        sda_lo <= '1';
                        state  <= STOP1;
                    end if;

                when STOP1 =>
                    if tick = '1' then
                        scl_lo <= '0';
                        state  <= STOP2;
                    end if;

                when STOP2 =>
                    if tick = '1' then
                        sda_lo <= '0';
                        state  <= STOP3;
                    end if;

                when STOP3 =>               -- bus libre avant la prochaine transaction
                    if tick = '1' then
                        busy_i <= '0';
                        done   <= '1';
                        nack   <= nack_i;
                        state  <= IDLE;
                    end if;

            end case;
        end if;
    end process;

end architecture;
