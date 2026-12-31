/* Private GPIO, RPMh, clock and SPI implementation for annibale_goodix.c. */
static vm_offset_t tlmm, gcc, se, rsc, cmd_db;

static inline uint32_t
rd(vm_offset_t address)
{
	return *(volatile uint32_t *)address;
}

static inline void
wr(vm_offset_t address, uint32_t value)
{
	*(volatile uint32_t *)address = value;
}

static void
sleep_us(uint32_t us)
{
	delay_for_interval(us, NSEC_PER_USEC);
}

static void
sleep_ms(uint32_t ms)
{
	delay_for_interval(ms, NSEC_PER_MSEC);
}

/* ---- pins (TLMM) ------------------------------------------------------------------------------- */

/*
 * REDMI K90 (annibale, SM8750 "sun", k90-port) Goodix touch bus parameters.
 * Values cross-checked against the phone's device tree and mainline
 * gcc-sm8750.c / pinctrl-sm8750.c (docs/analysis/annibale-hw-map.md).
 */

static uint32_t touch_steps = 5;  /* touch_hv_steps=1..5: database, GPIO, supplies, clocks, panel. */

#define TLMM_PHYS               0x0f100000UL
#define TLMM_SIZE               0x102000UL      /* vendor TLMM base + 0x100000, as in sm8750.dtsi */
#define GPIO_CFG(n)             (tlmm + 0x1000UL * (n))         /* [1:0] pull, [5:2] function, [8:6] drive, [9] output */
#define GPIO_IO(n)              (tlmm + 0x1000UL * (n) + 4)     /* bit 0 in, bit 1 out */
#define PULL_NONE               0
#define PULL_UP                 3

/* the pins of this phone, from its device tree (qup1_se2) */
#define PIN_MISO                40u
#define PIN_MOSI                41u
#define PIN_CLK                 42u
#define PIN_CS                  43u
#define PIN_INT                 162u      /* low = the chip has a report */
#define PIN_RESET               161u      /* low = in reset */
#define PIN_AVDD                114u      /* high = analog supply on */
#define PIN_FUNCTION_SPI        1         /* "qup1_se2": the first non-GPIO function of these pins */
static void
gpio_configure(unsigned pin, unsigned function, unsigned pull, unsigned ma, bool output)
{
	wr(GPIO_CFG(pin), pull | function << 2 | (ma / 2 - 1) << 6 | (output ? 1u << 9 : 0));
}

static void
gpio_set(unsigned pin, bool high)
{
	wr(GPIO_IO(pin), high ? 2 : 0);
}

static bool
gpio_get(unsigned pin)
{
	return (rd(GPIO_IO(pin)) & 1) != 0;
}

static void
gpio_output(unsigned pin, bool high, unsigned pull, unsigned ma)
{
	gpio_set(pin, high);            /* the level first, so that the pin never drives the wrong one */
	gpio_configure(pin, 0, pull, ma, true);
}

/* ---- the I/O supply (RPMh) ----------------------------------------------------------------------- */

#define CMD_DB_PHYS             0x81c60000UL            /* aop_cmd_db_region, qcom,cmd-db */
#define CMD_DB_SIZE             0x20000UL
#define RSC_PHYS                0x16520000UL            /* apps_rsc "drv-2"; its slots start at 0xd00 */
static unsigned rsc_version;
#define RSC_SIZE                0x10000UL
#define TCS(reg)                (rsc + 0xd00 + (reg))           /* command slot set 0, an "active" one */
#define TCS_IRQ_ENABLE          0x00
#define TCS_IRQ_STATUS          0x04
#define TCS_CONTROL             (rsc_version >= 3 ? 0x24 : 0x14)
#define TCS_STATUS              (rsc_version >= 3 ? 0x28 : 0x18) /* 0 while busy */

#define VRM_VOLTAGE             0               /* a regulator's registers, from its address: millivolts */
#define VRM_ENABLE              4
#define VRM_MODE                8
#define VRM_MODE_LDO_HPM        7

struct cmd_db_slave {
	uint16_t id, header_offset, data_offset, count, version, reserved[3];
};
struct cmd_db_header {
	uint32_t version;
	uint8_t magic[4];
	struct cmd_db_slave slave[8];
	uint32_t checksum, reserved;
	uint8_t data[];
};
struct cmd_db_entry {
	char id[8];
	uint32_t priority[2];
	uint32_t address;
	uint16_t length, offset;
};

/* The RPMh address of a resource by its name in the command database the boot loader left; 0 = none. */
static uint32_t
rpmh_address(const char *name)
{
	const struct cmd_db_header *db = (const struct cmd_db_header *)cmd_db;
	char id[8] = { 0 };

	if (db->magic[0] != 0xdb || db->magic[1] != 0x30 || db->magic[2] != 0x03 || db->magic[3] != 0x0c) {
		printf("goodix: no command database (magic %02x %02x %02x %02x)\n", db->magic[0], db->magic[1], db->magic[2],
		    db->magic[3]);
		return 0;
	}
	strlcpy(id, name, sizeof(id));
	for (unsigned s = 0; s < 8; s++) {
		const struct cmd_db_slave *slave = &db->slave[s];
		const struct cmd_db_entry *entry = (const struct cmd_db_entry *)(db->data + slave->header_offset);

		if (slave->id == 0 || slave->header_offset >= CMD_DB_SIZE - 0x1000 || slave->count > 512) {
			continue;
		}
		for (unsigned i = 0; i < slave->count; i++) {
			if (memcmp(entry[i].id, id, sizeof(id)) == 0) {
				return entry[i].address;
			}
		}
	}
	return 0;
}

/* The chip's I/O supply, by its name in this phone's command database: L12B of its PMIC ("ldob12", the goodix vdd-supply). */
static const char *supply_name = "ldob12";

static bool
io_supply_on(void)
{
	uint32_t base = rpmh_address(supply_name);
	uint32_t address[3] = { base + VRM_VOLTAGE, base + VRM_ENABLE, base + VRM_MODE };
	uint32_t data[3] = { 1800, 1, VRM_MODE_LDO_HPM };

	/* addresses of regulators ("VRM") have 4 in bits 19:16; a newer phone may encode them differently,
	 * so that this is only worth complaining about, not refusing over */
	if (base == 0) {
		printf("goodix: RPMh: no regulator \"%s\"\n", supply_name);
		return false;
	}
	if ((base >> 16 & 0xf) != 4) {
		printf("goodix: RPMh: \"%s\" address %#x is not tagged as a regulator, trying it anyway\n", supply_name, base);
	}
	printf("goodix: RPMh: %s is at %#x; slot status %#x, control %#x, irq enable %#x status %#x\n", supply_name, base,
	    rd(TCS(TCS_STATUS)), rd(TCS(TCS_CONTROL)), rd(TCS(TCS_IRQ_ENABLE)), rd(TCS(TCS_IRQ_STATUS)));
	if (!annibale_rpmh_tcs_send_fixed(0u, address, data, 3u, true)) {
		return false;
	}
	printf("goodix: I/O supply on (1.8 V)\n");
	return true;
}

/* ---- clocks (GCC) -------------------------------------------------------------------------------- */

#define GCC_PHYS                0x00100000UL
#define GCC_SIZE                0x60000UL
#define GCC_VOTE                (gcc + 0x52008)         /* the application processor's votes */
#define VOTE_QUP_BUS            (1u << 18 | 1u << 19 | 1u << 20 | 1u << 21)
#define VOTE_SE                 (1u << 24)              /* gcc_qupv3_wrap1_s2_clk: the engine's branch */
#define GCC_QUP1_M_AHB_CBCR     (gcc + 0x23140)         /* bit 31: the clock is off */
#define GCC_QUP1_S_AHB_CBCR     (gcc + 0x23144)
#define CLOCK_OFF               (1u << 31)
#define XO_HZ                   19200000

/* annibale: its engine (serial engine 6, the second of the second group) hangs off a fixed divider,
 * which hangs off a rate-selectable source; the names are mainline gcc-sm8750.c's */
#define A_SE2_HALT              (gcc + 0x1827c)         /* bit 31: the engine's clock is off */
#define A_S2_CLK_SRC_DIV        (gcc + 0x1828c)         /* [3:0]: plus one, the divider of the source below */
#define A_QSPI_REF_CFG          (gcc + 0x188c4)         /* [4:0] 2*divider-1, [10:8] source, [13:12] m/n */
#define A_QSPI_REF_M            (gcc + 0x188cc)
#define A_QSPI_REF_N            (gcc + 0x188d0)

static uint32_t se_source_hz, se_clock_select;

static uint32_t
rcg_rate(const uint32_t *parent, uint32_t cfg, uint32_t m, uint32_t not_n_minus_m)
{
	uint64_t hz = parent[cfg >> 8 & 7];
	uint32_t divider = cfg & 0x1f, mode = cfg >> 12 & 3;

	if (divider) {
		hz = hz * 2 / (divider + 1);
	}
	if (mode) {
		uint32_t n = (~not_n_minus_m & 0xffff) + (m & 0xffff);

		if (n) {
			hz = hz * (m & 0xffff) / n;
		}
	}
	return (uint32_t)hz;
}

/* annibale's parent set for the source of the fixed divider above its engine (mainline gcc_qupv3_wrap1_qspi_ref_clk_src) */
static const uint32_t annibale_parent[8] = { XO_HZ, 600000000, 500000000, 0, 0, 0, 300000000, 0 };

/* annibale: no rate selection at all — vote the branch on and take the rate the divider says.
 * Reading rather than writing the divider is deliberate: the boot loader or a started touch
 * daemon already left a working one, and nothing here needs a particular rate but a working clock. */
static bool
clocks_on(void)
{
	wr(GCC_VOTE, rd(GCC_VOTE) | VOTE_QUP_BUS);
	se_source_hz = rcg_rate(annibale_parent, rd(A_QSPI_REF_CFG), rd(A_QSPI_REF_M), rd(A_QSPI_REF_N));
	se_source_hz /= (rd(A_S2_CLK_SRC_DIV) & 0xf) + 1;
	if (se_source_hz == 0) {
		printf("goodix: engine clock source %#x reads as no rate at all\n", rd(A_QSPI_REF_CFG));
		return false;
	}
	se_clock_select = 0;
	wr(GCC_VOTE, rd(GCC_VOTE) | VOTE_SE);
	for (int i = 0; i < 1000; i++) {
		if (!(rd(A_SE2_HALT) & CLOCK_OFF)) {
			printf("goodix: engine clock %u Hz (source %#x, divider %#x)\n", se_source_hz, rd(A_QSPI_REF_CFG),
			    rd(A_S2_CLK_SRC_DIV));
			return true;
		}
		sleep_us(10);
	}
	printf("goodix: engine clock stays halted (%#x)\n", rd(A_SE2_HALT));
	return false;
}

/* ---- SPI through the serial engine (GENI) ---------------------------------------------------------- */

#define SE_PHYS                 0x00a88000UL            /* serial engine 6: "qup1_se2", the touch chip's SPI */
#define SE_SIZE                 0x4000UL
#define GENI_FORCE_DEFAULT      (se + 0x020)
#define GENI_OUTPUT_CTRL        (se + 0x024)
#define GENI_CGC_CTRL           (se + 0x028)
#define GENI_STATUS             (se + 0x040)    /* bit 0: a command is running */
#define GENI_SER_M_CLK_CFG      (se + 0x048)    /* bit 0 enable, [15:4] divider */
#define GENI_IF_DISABLE_RO      (se + 0x064)    /* bit 0: no FIFO interface */
#define GENI_FW_REVISION_RO     (se + 0x068)    /* [15:8] protocol: 1 = SPI */
#define GENI_CLK_SEL            (se + 0x07c)
#define SPI_CPHA                (se + 0x224)
#define SPI_LOOPBACK            (se + 0x22c)
#define SPI_CPOL                (se + 0x230)
#define SPI_DEMUX_OUTPUT_INV    (se + 0x24c)
#define SPI_DEMUX_SEL           (se + 0x250)
#define GENI_BYTE_GRAN          (se + 0x254)
#define GENI_DMA_MODE_EN        (se + 0x258)
#define SPI_TRANS_CFG           (se + 0x25c)
#define GENI_TX_PACKING_CFG0    (se + 0x260)
#define GENI_TX_PACKING_CFG1    (se + 0x264)
#define SPI_WORD_LEN            (se + 0x268)
#define SPI_TX_TRANS_LEN        (se + 0x26c)
#define SPI_RX_TRANS_LEN        (se + 0x270)
#define SPI_DELAY_COUNTERS      (se + 0x278)
#define GENI_RX_PACKING_CFG0    (se + 0x284)
#define GENI_RX_PACKING_CFG1    (se + 0x288)
#define GENI_M_CMD0             (se + 0x600)    /* [31:27] operation */
#define GENI_M_CMD_CTRL         (se + 0x604)    /* bit 2 cancel, bit 1 abort */
#define GENI_M_IRQ_STATUS       (se + 0x610)
#define GENI_M_IRQ_EN           (se + 0x614)
#define GENI_M_IRQ_CLEAR        (se + 0x618)
#define GENI_S_IRQ_CLEAR        (se + 0x648)
#define GENI_TX_FIFO            (se + 0x700)
#define GENI_RX_FIFO            (se + 0x780)
#define GENI_TX_FIFO_STATUS     (se + 0x800)    /* [27:0] words */
#define GENI_RX_FIFO_STATUS     (se + 0x804)    /* bit 31 last, [30:28] bytes of the last word, [24:0] words */
#define GENI_TX_WATERMARK       (se + 0x80c)
#define GENI_RX_WATERMARK       (se + 0x810)
#define GENI_RX_RFR_WATERMARK   (se + 0x814)
#define SE_DMA_TX_IRQ_CLR       (se + 0xc44)
#define SE_DMA_RX_IRQ_CLR       (se + 0xd44)
#define SE_GSI_EVENT_EN         (se + 0xe18)
#define SE_IRQ_EN               (se + 0xe1c)
#define SE_HW_PARAM_0           (se + 0xe24)    /* [21:16] FIFO depth in words */
#define SE_DMA_GENERAL_CFG      (se + 0xe30)

#define M_CMD_DONE              (1u << 0)
#define M_CMD_CANCEL            (1u << 4)
#define M_CMD_ABORT             (1u << 5)
#define M_ERRORS                ((1u << 1) | (1u << 2) | (1u << 3) | (1u << 24) | (1u << 25) | (1u << 28) | (1u << 29))
#define SPI_FULL_DUPLEX         (3u << 27)

static uint32_t fifo_depth;

/* 0 = ready; otherwise why the engine cannot be used */
static const char *
geni_spi_init(uint32_t hz)
{
	uint32_t divider;

	if ((rd(GENI_FW_REVISION_RO) >> 8 & 0xff) != 1) {
		return "the serial engine has no SPI firmware";
	}
	if (rd(GENI_IF_DISABLE_RO) & 1) {
		return "the serial engine's FIFO interface is disabled";
	}
	fifo_depth = rd(SE_HW_PARAM_0) >> 16 & 0x3f;
	if (fifo_depth < 4) {
		return "the serial engine reports no FIFO";
	}
	wr(SE_GSI_EVENT_EN, 0);
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
	wr(GENI_S_IRQ_CLEAR, 0xffffffff);
	wr(SE_DMA_TX_IRQ_CLR, 0xffffffff);
	wr(SE_DMA_RX_IRQ_CLR, 0xffffffff);
	wr(GENI_CGC_CTRL, rd(GENI_CGC_CTRL) | 0x7f);
	wr(SE_DMA_GENERAL_CFG, rd(SE_DMA_GENERAL_CFG) | 0xf);
	wr(GENI_OUTPUT_CTRL, 0x7f);
	wr(GENI_FORCE_DEFAULT, 1);
	wr(GENI_DMA_MODE_EN, rd(GENI_DMA_MODE_EN) & ~1u);
	wr(GENI_RX_WATERMARK, fifo_depth - 3);
	wr(GENI_RX_RFR_WATERMARK, fifo_depth - 2);
	wr(GENI_TX_WATERMARK, 0);
	/* the status bits we poll follow these enables; the interrupt itself stays masked at the GIC */
	wr(SE_IRQ_EN, rd(SE_IRQ_EN) | 0xf);
	wr(GENI_M_IRQ_EN, rd(GENI_M_IRQ_EN) | 0x7fc0007f);

	/* mode 0, chip select 0, 8 bits, most significant first, four bytes in a FIFO word */
	wr(SPI_LOOPBACK, 0);
	wr(SPI_DEMUX_SEL, 0);
	wr(SPI_CPHA, 0);
	wr(SPI_CPOL, 0);
	wr(SPI_DEMUX_OUTPUT_INV, 0);
	wr(SPI_TRANS_CFG, rd(SPI_TRANS_CFG) & ~2u);
	wr(SPI_DELAY_COUNTERS, 0);
	wr(GENI_TX_PACKING_CFG0, 0x0007f8fe);
	wr(GENI_TX_PACKING_CFG1, 0x000ffefe);
	wr(GENI_RX_PACKING_CFG0, 0x0007f8fe);
	wr(GENI_RX_PACKING_CFG1, 0x000ffefe);
	wr(GENI_BYTE_GRAN, 0);
	wr(SPI_WORD_LEN, 8 - 4);

	divider = (se_source_hz + hz - 1) / hz;
	wr(GENI_CLK_SEL, se_clock_select & 7);
	wr(GENI_SER_M_CLK_CFG, (divider ? divider : 1) << 4 | 1);
	return NULL;
}

static void
geni_drain(uint8_t *rx, uint32_t length, uint32_t *received)
{
	uint32_t status = rd(GENI_RX_FIFO_STATUS), words = status & 0x01ffffff, bytes = words * 4;

	if (status & 0x80000000u) {
		uint32_t valid = status >> 28 & 7;

		if (valid && valid < 4) {
			bytes -= 4 - valid;
		}
	}
	for (uint32_t i = 0; i < words; i++) {
		uint32_t word = rd(GENI_RX_FIFO);

		for (int j = 0; j < 4 && bytes; j++, bytes--) {
			if (*received < length) {
				if (rx) {
					rx[*received] = (uint8_t)(word >> (8 * j));
				}
				(*received)++;
			}
		}
	}
}

static void
geni_recover(void)
{
	wr(GENI_M_CMD_CTRL, 1u << 2);
	for (int i = 0; i < 2000 && !(rd(GENI_M_IRQ_STATUS) & M_CMD_CANCEL); i++) {
		sleep_us(100);
	}
	if (!(rd(GENI_M_IRQ_STATUS) & M_CMD_CANCEL)) {
		wr(GENI_M_CMD_CTRL, 1u << 1);
		for (int i = 0; i < 2000 && !(rd(GENI_M_IRQ_STATUS) & M_CMD_ABORT); i++) {
			sleep_us(100);
		}
	}
	for (int i = 0; i < 64 && (rd(GENI_RX_FIFO_STATUS) & 0x01ffffff); i++) {
		(void)rd(GENI_RX_FIFO);
	}
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
}

/* One transfer with the chip selected throughout: `length` bytes out (zeros without tx) and as many in. */
static bool
geni_transfer(const uint8_t *tx, uint8_t *rx, uint32_t length)
{
	static unsigned complaints;
	uint32_t sent = 0, received = 0, status = 0;
	uint64_t deadline;

	for (int i = 0; rd(GENI_STATUS) & 1; i++) {
		if (i > 2000) {
			geni_recover();
			break;
		}
		sleep_us(100);
	}
	wr(GENI_M_IRQ_CLEAR, 0xffffffff);
	wr(SPI_TX_TRANS_LEN, length);
	wr(SPI_RX_TRANS_LEN, length);
	wr(GENI_M_CMD0, SPI_FULL_DUPLEX);
	clock_interval_to_deadline(200, NSEC_PER_MSEC, &deadline);
	while (mach_absolute_time() < deadline) {
		while (sent < length && (rd(GENI_TX_FIFO_STATUS) & 0x0fffffff) + 1 < fifo_depth) {
			uint32_t word = 0;

			for (int j = 0; j < 4 && sent < length; j++, sent++) {
				word |= (uint32_t)(tx ? tx[sent] : 0) << (8 * j);
			}
			wr(GENI_TX_FIFO, word);
		}
		status = rd(GENI_M_IRQ_STATUS);
		geni_drain(rx, length, &received);
		if (status & M_ERRORS) {
			break;
		}
		if (status & M_CMD_DONE) {
			geni_drain(rx, length, &received);
			wr(GENI_M_IRQ_CLEAR, status);
			if (received == length) {
				return true;
			}
			break;
		}
	}
	if (complaints++ < 8) {
		printf("goodix: SPI transfer of %u bytes failed: status %#x, sent %u, received %u\n", length, status, sent,
		    received);
	}
	geni_recover();
	return false;
}

/* ---- SPI by hand, on the same pins ----------------------------------------------------------------- */

static unsigned bitbang_in, bitbang_out;        /* set before every use, from the pins of this phone */

static volatile uint32_t *bitbang_clk_io, *bitbang_out_io, *bitbang_in_io;

static void
bitbang_init(void)
{
	gpio_output(PIN_CS, true, PULL_NONE, 6);
	gpio_output(PIN_CLK, false, PULL_NONE, 6);
	gpio_output(bitbang_out, false, PULL_NONE, 6);
	gpio_configure(bitbang_in, 0, PULL_NONE, 2, false);
	bitbang_clk_io = (volatile uint32_t *)(GPIO_IO(PIN_CLK));
	bitbang_out_io = (volatile uint32_t *)(GPIO_IO(bitbang_out));
	bitbang_in_io = (volatile uint32_t *)(GPIO_IO(bitbang_in));
}

static bool
bitbang_transfer(const uint8_t *tx, uint8_t *rx, uint32_t length)
{
	volatile uint32_t *clk = bitbang_clk_io, *out = bitbang_out_io, *in = bitbang_in_io;

	gpio_set(PIN_CS, false);
	if (tx == NULL) {
		*out = 2;
		for (uint32_t i = 0; i < length; i++) {
			uint8_t v;

			*clk = 2; v = (uint8_t)((*in & 1) << 7);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 6);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 5);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 4);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 3);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 2);
			*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 1);
			*clk = 0; *clk = 2; v |= (uint8_t)(*in & 1);
			*clk = 0;
			if (rx) {
				rx[i] = v;
			}
		}
	} else {
		for (uint32_t i = 0; i < length; i++) {
			uint8_t o = tx[i], v = 0;

			for (int bit = 7; bit >= 0; bit--) {
				*out = (o >> bit & 1) ? 2 : 0;
				*clk = 2;
				if (rx) {
					v = (uint8_t)(v << 1 | (*in & 1));
				}
				*clk = 0;
			}
			if (rx) {
				rx[i] = v;
			}
		}
	}
	gpio_set(PIN_CS, true);
	return true;
}

static bool
bitbang_transfer_split(const uint8_t *hdr, uint32_t hdr_len, uint8_t *rx, uint32_t rx_len)
{
	volatile uint32_t *clk = bitbang_clk_io, *out = bitbang_out_io, *in = bitbang_in_io;

	gpio_set(PIN_CS, false);
	for (uint32_t i = 0; i < hdr_len; i++) {
		uint8_t o = hdr[i];
		for (int bit = 7; bit >= 0; bit--) {
			*out = (o >> bit & 1) ? 2 : 0;
			*clk = 2;
			(void)*in;
			*clk = 0;
		}
	}
	*out = 0;
	for (uint32_t i = 0; i < rx_len; i++) {
		uint8_t v;

		*clk = 2; v = (uint8_t)((*in & 1) << 7);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 6);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 5);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 4);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 3);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 2);
		*clk = 0; *clk = 2; v |= (uint8_t)((*in & 1) << 1);
		*clk = 0; *clk = 2; v |= (uint8_t)(*in & 1);
		*clk = 0;
		if (rx) {
			rx[i] = v;
		}
	}
	gpio_set(PIN_CS, true);
	return true;
}

static bool (*spi_transfer)(const uint8_t *tx, uint8_t *rx, uint32_t length);

#ifdef ANNIBALE_TOUCH_USE_GPI

/* ---- QUPv3 GPI/GSI hardware SPI DMA (gpi@a00000, GPII 1, qup1_se2) ----------------------------- */

#define GPI_PHYS                0x00a00000UL
#define GPI_SIZE                0x60000UL
#define GPI_EE_OFFSET           0x10000UL
#define GPI_GPII_ID             1u              /* GPII 1 (gpii-mask 0x1e: 1..4 owned by APPS) */
#define GPI_SE_ID               2u              /* qup1_se2 */
#define GPI_PROTO_SPI           1u              /* QCOM_GPI_SPI */
#define GPI_SMMU_STREAM_GPI     0xb6u           /* gpi@a00000 apps_smmu SID */
#define GPI_SMMU_STREAM_QUP     0xa3u           /* qupv3_1 apps_smmu SID */

#define GPI_CH_TX               0u
#define GPI_CH_RX               1u
#define GPI_TRE_SIZE            16u
#define GPI_CH_RING_BYTES       1024u           /* 64 TREs, naturally aligned */
#define GPI_EV_RING_BYTES       2048u           /* 128 EREs, naturally aligned */
#define GPI_DMA_BUF_MAX         4096u

#define GPI_BASE(n)             (gpi_base + GPI_EE_OFFSET + 0x4000UL * (n))
#define GPI_CH_CTX(k)           (gpii_base + 0x0000UL + 0x80UL * (k))
#define GPI_CH_QOS(k)           (gpii_base + 0x005cUL + 0x80UL * (k))
#define GPI_CH_SCRATCH(k, i)    (gpii_base + 0x0060UL + 0x80UL * (k) + 4UL * (i))
#define GPI_EV_CTX              (gpii_base + 0x1000UL)
#define GPI_CH_DB(k)            (gpii_base + 0x2000UL + 8UL * (k))
#define GPI_EV_DB               (gpii_base + 0x2100UL)
#define GPI_STATUS              (gpii_base + 0x3000UL)
#define GPI_CH_CMD              (gpii_base + 0x3008UL)
#define GPI_EV_CMD              (gpii_base + 0x3010UL)
#define GPI_TYPE_IRQ            (gpii_base + 0x3080UL)
#define GPI_TYPE_IRQ_MSK        (gpii_base + 0x3088UL)
#define GPI_SRC_CH_IRQ          (gpii_base + 0x3090UL)
#define GPI_SRC_EV_IRQ          (gpii_base + 0x3094UL)
#define GPI_SRC_CH_IRQ_MSK      (gpii_base + 0x3098UL)
#define GPI_SRC_EV_IRQ_MSK      (gpii_base + 0x309cUL)
#define GPI_SRC_CH_IRQ_CLR      (gpii_base + 0x30a0UL)
#define GPI_SRC_EV_IRQ_CLR      (gpii_base + 0x30a4UL)
#define GPI_SRC_IEOB_IRQ_MSK    (gpii_base + 0x30b8UL)
#define GPI_SRC_IEOB_IRQ_CLR    (gpii_base + 0x30c0UL)
#define GPI_GLOB_IRQ_STTS       (gpii_base + 0x3100UL)
#define GPI_GLOB_IRQ_EN         (gpii_base + 0x3108UL)
#define GPI_GLOB_IRQ_CLR        (gpii_base + 0x3110UL)
#define GPI_GPII_IRQ_STTS       (gpii_base + 0x3118UL)
#define GPI_GPII_IRQ_EN         (gpii_base + 0x3120UL)
#define GPI_GPII_IRQ_CLR        (gpii_base + 0x3128UL)
#define GPI_INTSET              (gpii_base + 0x3180UL)
#define GPI_MSI_BASE_LSB        (gpii_base + 0x3188UL)
#define GPI_MSI_BASE_MSB        (gpii_base + 0x318cUL)
#define GPI_ERROR_LOG           (gpii_base + 0x3200UL)
#define GPI_GPII_SCRATCH_0      (gpii_base + 0x3400UL)
#define GPI_GPII_SCRATCH_1      (gpii_base + 0x3404UL)

#define A_QSPI_REF_CMD          (gcc + 0x188c0)
#define A_QSPI_REF_DFSR         (gcc + 0x188d4)         /* bit 0: DFS enabled */
#define A_QSPI_PERF_CFG(l)      (gcc + 0x188dc + 4UL * (l))
#define A_QSPI_PERF_M(l)        (gcc + 0x1891c + 4UL * (l))
#define A_QSPI_PERF_N(l)        (gcc + 0x1895c + 4UL * (l))

static vm_offset_t gpi_base, gpii_base;
static vm_offset_t gpi_dma_va;
static uint64_t gpi_dma_pa;
static uint8_t *gpi_tx_ring, *gpi_rx_ring, *gpi_ev_ring, *gpi_tx_buf, *gpi_rx_buf;
static uint64_t gpi_tx_ring_pa, gpi_rx_ring_pa, gpi_ev_ring_pa, gpi_tx_buf_pa, gpi_rx_buf_pa;
static uint32_t gpi_tx_wp, gpi_rx_wp, gpi_ev_rp, gpi_ev_wp;
static uint32_t gpi_clk_src, gpi_clk_div, gpi_actual_hz;
static bool gpi_ready, gpi_rx_ev_logged;

static void
clocks_select_spi_rate(uint32_t target_hz, uint32_t *clk_src_out, uint32_t *clk_div_out, uint32_t *actual_hz_out)
{
	uint32_t s2_div = (rd(A_S2_CLK_SRC_DIV) & 0xfu) + 1u;
	uint32_t dfsr = rd(A_QSPI_REF_DFSR);
	uint32_t best_src = 0, best_div = 1, best_hz = 0;

	if (dfsr & 1u) {
		uint32_t best_err = 0xffffffffu;

		for (uint32_t l = 0; l < 8u; l++) {
			uint32_t r_hz = rcg_rate(annibale_parent, rd(A_QSPI_PERF_CFG(l)),
			    rd(A_QSPI_PERF_M(l)), rd(A_QSPI_PERF_N(l))) / s2_div;

			if (r_hz == 0) {
				continue;
			}
			uint32_t div = (r_hz + target_hz - 1u) / target_hz;
			if (div < 1u) {
				div = 1u;
			} else if (div > 0xfffu) {
				div = 0xfffu;
			}
			uint32_t hz = r_hz / div;
			uint32_t err = hz <= target_hz ? target_hz - hz : hz - target_hz;

			if (hz > 0 && (best_hz == 0 || err < best_err)) {
				best_err = err;
				best_src = l;
				best_div = div;
				best_hz = hz;
			}
		}
		if (best_hz != 0) {
			*clk_src_out = best_src;
			*clk_div_out = best_div;
			*actual_hz_out = best_hz;
			return;
		}
	}
	/* Non-DFS RCG: boost source to 100 MHz (GPLL0 600 MHz / 6) when target exceeds current source. */
	if (target_hz > se_source_hz && !(rd(A_QSPI_REF_CMD) & 1u)) {
		uint32_t old_cfg = rd(A_QSPI_REF_CFG);
		uint32_t new_cfg = (old_cfg & (1u << 20)) | (1u << 8) | 11u; /* GPLL0_OUT_MAIN (600 MHz) / 6 = 100 MHz */

		wr(A_QSPI_REF_M, 0);
		wr(A_QSPI_REF_N, 0);
		wr(A_QSPI_REF_CFG, new_cfg);
		wr(A_QSPI_REF_CMD, rd(A_QSPI_REF_CMD) | 1u);
		for (int i = 0; i < 1000 && (rd(A_QSPI_REF_CMD) & 1u); i++) {
			sleep_us(1);
		}
		if (!(rd(A_QSPI_REF_CMD) & 1u)) {
			uint32_t new_hz = rcg_rate(annibale_parent, rd(A_QSPI_REF_CFG),
			    rd(A_QSPI_REF_M), rd(A_QSPI_REF_N)) / s2_div;

			if (new_hz > 0 && !(rd(A_SE2_HALT) & CLOCK_OFF)) {
				se_source_hz = new_hz;
				printf("fts: bumped SE2 source clock to %u Hz (cfg %#x)\n", se_source_hz, rd(A_QSPI_REF_CFG));
			} else {
				wr(A_QSPI_REF_CFG, old_cfg);
				wr(A_QSPI_REF_CMD, rd(A_QSPI_REF_CMD) | 1u);
				for (int i = 0; i < 1000 && (rd(A_QSPI_REF_CMD) & 1u); i++) {
					sleep_us(1);
				}
			}
		} else {
			printf("fts: SE2 RCG update timed out (cmd %#x cfg %#x), keeping %u Hz\n",
			    rd(A_QSPI_REF_CMD), rd(A_QSPI_REF_CFG), se_source_hz);
		}
	}
	uint32_t div = (se_source_hz + target_hz - 1u) / target_hz;
	if (div < 1u) {
		div = 1u;
	} else if (div > 0xfffu) {
		div = 0xfffu;
	}
	*clk_src_out = 0;
	*clk_div_out = div;
	*actual_hz_out = se_source_hz / div;
}

static void
gpi_drain_status_irqs(void)
{
	uint32_t st;

	if ((st = rd(GPI_SRC_CH_IRQ)) != 0) {
		wr(GPI_SRC_CH_IRQ_CLR, st);
	}
	if ((st = rd(GPI_SRC_EV_IRQ)) != 0) {
		wr(GPI_SRC_EV_IRQ_CLR, st);
	}
	wr(GPI_SRC_IEOB_IRQ_CLR, 1u);
	if ((st = rd(GPI_GLOB_IRQ_STTS)) != 0) {
		wr(GPI_GLOB_IRQ_CLR, st);
		wr(GPI_ERROR_LOG, 0);
	}
	if ((st = rd(GPI_GPII_IRQ_STTS)) != 0) {
		wr(GPI_GPII_IRQ_CLR, st);
	}
}

static bool
gpi_send_ev_cmd(uint32_t opcode, uint32_t want_state)
{
	wr(GPI_SRC_EV_IRQ_CLR, 0xffffffffu);
	__builtin_arm_dsb(0xf);
	wr(GPI_EV_CMD, (opcode << 24) | 0u);
	for (int i = 0; i < 2500; i++) {
		uint32_t ev_irq = rd(GPI_SRC_EV_IRQ);
		uint32_t st = (rd(GPI_EV_CTX + 0x00) >> 20) & 0xfu;

		if (ev_irq != 0) {
			wr(GPI_SRC_EV_IRQ_CLR, ev_irq);
			if (want_state == 0xffu || st == want_state) {
				return true;
			}
			printf("fts: gpi ev cmd %u ended in state %u (want %u, err %#x)\n",
			    opcode, st, want_state, rd(GPI_ERROR_LOG));
			return false;
		}
		if (want_state != 0xffu && st == want_state) {
			return true;
		}
		sleep_us(100);
	}
	printf("fts: gpi ev cmd %u timed out (type_irq %#x ev_ctx0 %#x err %#x)\n",
	    opcode, rd(GPI_TYPE_IRQ), rd(GPI_EV_CTX + 0x00), rd(GPI_ERROR_LOG));
	return false;
}

static bool
gpi_send_ch_cmd(uint32_t chid, uint32_t opcode, uint32_t want_state)
{
	wr(GPI_SRC_CH_IRQ_CLR, 1u << chid);
	__builtin_arm_dsb(0xf);
	wr(GPI_CH_CMD, (opcode << 24) | chid);
	for (int i = 0; i < 2500; i++) {
		uint32_t ch_irq = rd(GPI_SRC_CH_IRQ);
		uint32_t st = (rd(GPI_CH_CTX(chid) + 0x00) >> 20) & 0xfu;

		if (ch_irq & (1u << chid)) {
			wr(GPI_SRC_CH_IRQ_CLR, 1u << chid);
			if (st == 4u) { /* CH_STATE_STOP_IN_PROC */
				sleep_us(50);
				continue;
			}
			if (want_state == 0xffu || st == want_state) {
				return true;
			}
			printf("fts: gpi ch%u cmd %u ended in state %u (want %u, err %#x)\n",
			    chid, opcode, st, want_state, rd(GPI_ERROR_LOG));
			return false;
		}
		if (want_state != 0xffu && st == want_state) {
			return true;
		}
		sleep_us(100);
	}
	printf("fts: gpi ch%u cmd %u timed out (type_irq %#x ch_ctx0 %#x err %#x)\n",
	    chid, opcode, rd(GPI_TYPE_IRQ), rd(GPI_CH_CTX(chid) + 0x00), rd(GPI_ERROR_LOG));
	return false;
}

static void
gpi_spi_set_speed(uint32_t target_hz)
{
	clocks_select_spi_rate(target_hz, &gpi_clk_src, &gpi_clk_div, &gpi_actual_hz);
}

static const char *
gpi_spi_init(uint32_t target_hz)
{
	if ((rd(GENI_FW_REVISION_RO) >> 8 & 0xffu) != 1u) {
		return "the serial engine has no SPI firmware";
	}
	if (!annibale_apps_smmu_bypass(GPI_SMMU_STREAM_GPI)) {
		return "apps SMMU bypass failed for gpi@a00000";
	}
	(void)annibale_apps_smmu_bypass(GPI_SMMU_STREAM_QUP);

	if (gpi_base == 0) {
		gpi_base = ml_io_map(GPI_PHYS, GPI_SIZE);
		if (gpi_base == 0) {
			return "cannot map gpi@a00000";
		}
		gpii_base = GPI_BASE(GPI_GPII_ID);
	}
	if (!(rd(GPI_STATUS) & 1u)) {
		return "GSI is not enabled on GPII 1";
	}
	if (gpi_dma_va == 0) {
		if (kmem_alloc_contig(kernel_map, &gpi_dma_va, 16384u, PAGE_MASK, 0, 0,
		    KMA_KOBJECT | KMA_ZERO | KMA_DATA, VM_KERN_MEMORY_IOKIT) != KERN_SUCCESS) {
			return "cannot allocate 16 KiB DMA page for GPI rings";
		}
		gpi_dma_pa = kvtophys(gpi_dma_va);
		if (gpi_dma_pa == 0 || (gpi_dma_pa & (GPI_EV_RING_BYTES - 1u)) != 0) {
			return "GPI DMA page physical address invalid or unaligned";
		}
		gpi_tx_ring = (uint8_t *)(gpi_dma_va + 0x0000u);
		gpi_rx_ring = (uint8_t *)(gpi_dma_va + 0x0400u);
		gpi_ev_ring = (uint8_t *)(gpi_dma_va + 0x0800u);
		gpi_tx_buf  = (uint8_t *)(gpi_dma_va + 0x1000u);
		gpi_rx_buf  = (uint8_t *)(gpi_dma_va + 0x2000u);
		gpi_tx_ring_pa = gpi_dma_pa + 0x0000u;
		gpi_rx_ring_pa = gpi_dma_pa + 0x0400u;
		gpi_ev_ring_pa = gpi_dma_pa + 0x0800u;
		gpi_tx_buf_pa  = gpi_dma_pa + 0x1000u;
		gpi_rx_buf_pa  = gpi_dma_pa + 0x2000u;
		FlushPoC_DcacheRegion(gpi_dma_va, 16384u);
	}

	/* Configure GENI SE2 for GPI DMA mode (matching spi-geni-qcom.c / qcom-geni-se.c). */
	uint32_t fdepth = (rd(SE_HW_PARAM_0) >> 16) & 0x3fu;
	if (fdepth < 4u) {
		fdepth = 16u;
	}
	wr(SE_GSI_EVENT_EN, 0);
	wr(GENI_M_IRQ_CLEAR, 0xffffffffu);
	wr(GENI_S_IRQ_CLEAR, 0xffffffffu);
	wr(SE_DMA_TX_IRQ_CLR, 0xffffffffu);
	wr(SE_DMA_RX_IRQ_CLR, 0xffffffffu);
	wr(GENI_CGC_CTRL, rd(GENI_CGC_CTRL) | 0x7fu);
	wr(SE_DMA_GENERAL_CFG, rd(SE_DMA_GENERAL_CFG) | 0xfu);
	wr(GENI_OUTPUT_CTRL, 0x7fu);
	wr(GENI_FORCE_DEFAULT, 1u);
	wr(GENI_RX_WATERMARK, fdepth - 3u);
	wr(GENI_RX_RFR_WATERMARK, fdepth - 2u);
	wr(SE_IRQ_EN, 0);
	wr(GENI_M_IRQ_EN, rd(GENI_M_IRQ_EN) & ~((1u << 0) | (1u << 26) | (1u << 27) | (1u << 30)));
	wr(GENI_DMA_MODE_EN, 1u);
	wr(SE_GSI_EVENT_EN, 0xfu);
	wr(SPI_TRANS_CFG, rd(SPI_TRANS_CFG) & ~2u);

	/* Enable GPII 1 status bits (polled; GIC line stays masked). */
	gpi_drain_status_irqs();
	wr(GPI_TYPE_IRQ_MSK, 0x4fu);
	wr(GPI_SRC_IEOB_IRQ_MSK, 0x1u);
	wr(GPI_SRC_CH_IRQ_MSK, 0x3u);
	wr(GPI_SRC_EV_IRQ_MSK, 0x1u);
	wr(GPI_GLOB_IRQ_EN, 0xfu);
	wr(GPI_GPII_IRQ_EN, 0xfu);
	wr(GPI_MSI_BASE_LSB, 0);
	wr(GPI_MSI_BASE_MSB, 0);
	wr(GPI_GPII_SCRATCH_0, 0);
	wr(GPI_GPII_SCRATCH_1, 0);
	wr(GPI_INTSET, 1u);
	wr(GPI_ERROR_LOG, 0);

	/* Clean up any previously allocated channels if re-initializing. */
	for (uint32_t k = 0; k < 2u; k++) {
		uint32_t st = (rd(GPI_CH_CTX(k) + 0x00) >> 20) & 0xfu;
		if (st == 2u) {
			(void)gpi_send_ch_cmd(k, 2u, 3u);   /* STOP */
		}
		if (st != 0u) {
			(void)gpi_send_ch_cmd(k, 9u, 1u);   /* RESET */
			(void)gpi_send_ch_cmd(k, 10u, 0xffu); /* DEALLOC */
		}
	}
	if (((rd(GPI_EV_CTX + 0x00) >> 20) & 0xfu) != 0u) {
		(void)gpi_send_ev_cmd(10u, 0xffu);          /* EV DEALLOC */
	}

	/* Allocate and program Event Ring 0. */
	if (!gpi_send_ev_cmd(0u, 1u)) {
		return "GPII 1 EV ring allocate failed";
	}
	wr(GPI_EV_CTX + 0x00, (GPI_TRE_SIZE << 24) | (1u << 16) | 2u); /* el_size=16, IRQ, GPI_EV */
	wr(GPI_EV_CTX + 0x04, GPI_EV_RING_BYTES);
	wr(GPI_EV_CTX + 0x08, (uint32_t)gpi_ev_ring_pa);
	wr(GPI_EV_CTX + 0x0c, (uint32_t)(gpi_ev_ring_pa >> 32));
	wr(GPI_EV_DB  + 0x04, (uint32_t)(gpi_ev_ring_pa >> 32));
	wr(GPI_EV_CTX + 0x20, 0);
	wr(GPI_EV_CTX + 0x28, 0);
	wr(GPI_EV_CTX + 0x2c, 0);
	wr(GPI_EV_CTX + 0x30, 0);
	wr(GPI_EV_CTX + 0x34, 0);
	gpi_ev_rp = 0;
	gpi_ev_wp = GPI_EV_RING_BYTES - GPI_TRE_SIZE;
	__builtin_arm_dsb(0xf);
	wr(GPI_EV_DB + 0x00, (uint32_t)(gpi_ev_ring_pa + gpi_ev_wp));

	/* Allocate and program CH0 (TX, dir=1) and CH1 (RX, dir=0). */
	for (uint32_t k = 0; k < 2u; k++) {
		uint64_t rpa = k == GPI_CH_TX ? gpi_tx_ring_pa : gpi_rx_ring_pa;
		uint32_t dir = k == GPI_CH_TX ? 1u : 0u;
		uint32_t pair = k ^ 1u;

		if (!gpi_send_ch_cmd(k, 0u, 1u)) {
			return "GPII 1 channel allocate failed";
		}
		wr(GPI_CH_CTX(k) + 0x00, (GPI_TRE_SIZE << 24) | (0u << 14) | (dir << 3) | 2u);
		wr(GPI_CH_CTX(k) + 0x04, GPI_CH_RING_BYTES);
		wr(GPI_CH_CTX(k) + 0x08, (uint32_t)rpa);
		wr(GPI_CH_CTX(k) + 0x0c, (uint32_t)(rpa >> 32));
		wr(GPI_CH_DB(k)  + 0x04, (uint32_t)(rpa >> 32));
		wr(GPI_CH_SCRATCH(k, 0), (pair << 16) | (GPI_PROTO_SPI << 4) | GPI_SE_ID);
		wr(GPI_CH_SCRATCH(k, 1), 0);
		wr(GPI_CH_SCRATCH(k, 2), 0);
		wr(GPI_CH_SCRATCH(k, 3), 0);
		wr(GPI_CH_QOS(k), 1u);
	}
	__builtin_arm_dsb(0xf);
	gpi_tx_wp = 0;
	gpi_rx_wp = 0;

	/* Start CH0 and CH1. */
	for (uint32_t k = 0; k < 2u; k++) {
		if (!gpi_send_ch_cmd(k, 1u, 2u)) {
			return "GPII 1 channel start failed";
		}
	}

	gpi_spi_set_speed(target_hz);
	gpi_ready = true;
	printf("fts: GPI/GSI DMA ready on GPII %u SE %u (pa %#llx, clk_src=%u clk_div=%u -> %u Hz, dfsr %#x)\n",
	    GPI_GPII_ID, GPI_SE_ID, (unsigned long long)gpi_dma_pa, gpi_clk_src, gpi_clk_div, gpi_actual_hz,
	    rd(A_QSPI_REF_DFSR));
	return NULL;
}

static inline void
gpi_push_tre(uint8_t *ring, uint32_t *wp, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3)
{
	uint32_t *slot = (uint32_t *)(ring + *wp);

	slot[0] = d0;
	slot[1] = d1;
	slot[2] = d2;
	slot[3] = d3;
	*wp = (*wp + GPI_TRE_SIZE) & (GPI_CH_RING_BYTES - 1u);
}

static bool
gpi_spi_transfer(const uint8_t *tx, uint8_t *rx, uint32_t length)
{
	static unsigned gpi_complaints;

	if (!gpi_ready || length == 0 || length > GPI_DMA_BUF_MAX) {
		return false;
	}
	if (tx) {
		memcpy(gpi_tx_buf, tx, length);
	} else {
		memset(gpi_tx_buf, 0, length);
	}
	CleanPoC_DcacheRegion((vm_offset_t)gpi_tx_buf, length);
	if (rx) {
		FlushPoC_DcacheRegion((vm_offset_t)gpi_rx_buf, length);
	}

	/* RX TRE (CH1): DMA IN with IEOT. */
	gpi_push_tre(gpi_rx_ring, &gpi_rx_wp,
	    (uint32_t)gpi_rx_buf_pa,
	    (uint32_t)(gpi_rx_buf_pa >> 32),
	    length & 0xffffffu,
	    (0x10u << 16) | (1u << 9));

	/* TX TREs (CH0): CONFIG0 + GO (SPI_DUPLEX, CHAIN|LINK) + DMA OUT (IEOT). */
	gpi_push_tre(gpi_tx_ring, &gpi_tx_wp,
	    (4u & 0x1fu) | (1u << 24) | (1u << 25),
	    0u,
	    (gpi_clk_div & 0xfffu) | ((gpi_clk_src & 0xfu) << 16),
	    (0x22u << 16) | (1u << 0));
	gpi_push_tre(gpi_tx_ring, &gpi_tx_wp,
	    3u, /* SPI_DUPLEX=3, CS=0, FRAG=0 */
	    0u,
	    0u,
	    (0x20u << 16) | (1u << 0) | (1u << 11));
	gpi_push_tre(gpi_tx_ring, &gpi_tx_wp,
	    (uint32_t)gpi_tx_buf_pa,
	    (uint32_t)(gpi_tx_buf_pa >> 32),
	    length & 0xffffffu,
	    (0x10u << 16) | (1u << 9));

	CleanPoC_DcacheRegion((vm_offset_t)gpi_rx_ring, GPI_CH_RING_BYTES);
	CleanPoC_DcacheRegion((vm_offset_t)gpi_tx_ring, GPI_CH_RING_BYTES);
	__builtin_arm_dsb(0xf);

	/* Ring RX doorbell first, then TX doorbell (same order as spi-geni-qcom.c). */
	wr(GPI_CH_DB(GPI_CH_RX), (uint32_t)(gpi_rx_ring_pa + gpi_rx_wp));
	__builtin_arm_dsb(0xf);
	wr(GPI_CH_DB(GPI_CH_TX), (uint32_t)(gpi_tx_ring_pa + gpi_tx_wp));

	bool got_tx = false, got_rx = false, had_err = false;
	uint64_t deadline, tx_done_at = 0;
	uint64_t now;

	clock_interval_to_deadline(50, NSEC_PER_MSEC, &deadline);
	/* Let DMA run without burning CPU: a full 1511-byte frame at 25 MHz takes ~485 us. */
	if (length > 64u) {
		sleep_us(250);
	}

	while ((now = mach_absolute_time()) < deadline) {
		uint32_t hw_rp_lo = rd(GPI_EV_CTX + 0x10);
		bool progressed = false;

		while (hw_rp_lo != (uint32_t)(gpi_ev_ring_pa + gpi_ev_rp)) {
			vm_offset_t slot_va = (vm_offset_t)(gpi_ev_ring + gpi_ev_rp);
			FlushPoC_DcacheRegion(slot_va, GPI_TRE_SIZE);
			const volatile uint32_t *ere = (const volatile uint32_t *)slot_va;
			uint32_t dw2 = ere[2], dw3 = ere[3];
			uint8_t code = (uint8_t)(dw2 >> 24);
			uint8_t type = (uint8_t)((dw3 >> 16) & 0xffu);
			uint8_t chid = (uint8_t)(dw3 >> 24);

			if (type == 0x22u || type == 0x30u) {
				if (code == 16u) {
					had_err = true;
				}
				if (chid == GPI_CH_TX) {
					got_tx = true;
					if (tx_done_at == 0) {
						clock_interval_to_deadline(250, NSEC_PER_USEC, &tx_done_at);
					}
				} else if (chid == GPI_CH_RX) {
					got_rx = true;
				}
			}
			gpi_ev_rp = (gpi_ev_rp + GPI_TRE_SIZE) & (GPI_EV_RING_BYTES - 1u);
			gpi_ev_wp = (gpi_ev_wp + GPI_TRE_SIZE) & (GPI_EV_RING_BYTES - 1u);
			progressed = true;
			hw_rp_lo = rd(GPI_EV_CTX + 0x10);
		}
		if (progressed) {
			__builtin_arm_dsb(0xf);
			wr(GPI_EV_DB + 0x00, (uint32_t)(gpi_ev_ring_pa + gpi_ev_wp));
			wr(GPI_SRC_IEOB_IRQ_CLR, 1u);
		}
		if (got_tx && got_rx) {
			break;
		}
		if (got_tx && tx_done_at != 0 && now >= tx_done_at) {
			break;
		}
		sleep_us(40);
	}

	if (!got_tx || had_err) {
		if (gpi_complaints++ < 8u) {
			printf("fts: GPI transfer len=%u failed (tx=%u rx=%u err=%u ch0=%#x ch1=%#x ev_rp=%#x glob=%#x errlog=%#x)\n",
			    length, got_tx, got_rx, had_err,
			    rd(GPI_CH_CTX(0) + 0x00), rd(GPI_CH_CTX(1) + 0x00),
			    rd(GPI_EV_CTX + 0x10), rd(GPI_GLOB_IRQ_STTS), rd(GPI_ERROR_LOG));
		}
		gpi_drain_status_irqs();
		return false;
	}
	if (!gpi_rx_ev_logged) {
		gpi_rx_ev_logged = true;
		printf("fts: GPI first transfer ok (len=%u tx_ev=%u rx_ev=%u)\n", length, got_tx, got_rx);
	}
	if (rx) {
		FlushPoC_DcacheRegion((vm_offset_t)gpi_rx_buf, length);
		memcpy(rx, gpi_rx_buf, length);
	}
	return true;
}

#endif /* ANNIBALE_TOUCH_USE_GPI */
