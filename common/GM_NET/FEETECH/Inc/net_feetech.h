#ifndef _GM_NET_FEETECH_H_
#define _GM_NET_FEETECH_H_

#include <stdint.h>

/*************************************************
fail : net_feetech.h
Feetech(HLS/STS) 서보 버스 프로토콜 - 패킷 빌드/파싱 (전송 계층 무관)
- 프레임 : FF FF ID LENGTH INSTRUCTION|ERROR PARAM... CHECKSUM
- LENGTH = PARAM 개수 + 2
- CHECKSUM = ~(ID + LENGTH + INST + ΣPARAM) & 0xFF
- 2바이트 값은 리틀엔디언, 음수는 부호-크기 (|v| | 0x8000). 2의 보수 아님!
- 메모리 테이블은 HLS 시리즈 기준 (44번지 = Goal Torque. STS의 Goal Time과 다름)
PC 툴(FeetechHls.Core PacketCodec/PacketParser)과 동일 동작.
**************************************************/

#define FT_HEADER			0xFF
#define FT_BROADCAST_ID		0xFE
#define FT_MAX_ID			253

#ifndef FT_MAX_PARAM
#define FT_MAX_PARAM		64					//한 패킷 최대 PARAM 바이트
#endif
#define FT_MAX_PACKET		(FT_MAX_PARAM + 6)	//FF FF ID LEN INST ... CHK
#define FT_MIN_LENGTH		2
#define FT_MAX_LENGTH		(FT_MAX_PARAM + 2)

/* 명령 코드 */
#define FT_INST_PING		0x01
#define FT_INST_READ		0x02
#define FT_INST_WRITE		0x03
#define FT_INST_REG_WRITE	0x04
#define FT_INST_ACTION		0x05
#define FT_INST_RESET		0x06
#define FT_INST_SYNC_READ	0x82
#define FT_INST_SYNC_WRITE	0x83

/* 응답 ERROR 비트 [확인필요] */
#define FT_ERR_VOLTAGE		(1 << 0)
#define FT_ERR_SENSOR		(1 << 1)
#define FT_ERR_OVERHEAT		(1 << 2)
#define FT_ERR_OVERCURRENT	(1 << 3)
#define FT_ERR_OVERLOAD		(1 << 5)

/* HLS 메모리 테이블 */
#define HLS_REG_MODEL_NUMBER	3	//2 R
#define HLS_REG_ID				5	//1 EPROM
#define HLS_REG_BAUD_RATE		6	//1 EPROM
#define HLS_REG_SECOND_ID		7	//1 EPROM
#define HLS_REG_MIN_ANGLE		9	//2 EPROM
#define HLS_REG_MAX_ANGLE		11	//2 EPROM
#define HLS_REG_CW_DEAD_BAND	26	//1 EPROM
#define HLS_REG_CCW_DEAD_BAND	27	//1 EPROM
#define HLS_REG_POSITION_OFS	31	//2 EPROM (부호-크기)
#define HLS_REG_MODE			33	//1 EPROM 0=위치 1=정속 2=정력
#define HLS_REG_TORQUE_ENABLE	40	//1 SRAM
#define HLS_REG_ACC				41	//1 SRAM
#define HLS_REG_GOAL_POSITION	42	//2 SRAM
#define HLS_REG_GOAL_TORQUE		44	//2 SRAM (HLS 전용)
#define HLS_REG_GOAL_SPEED		46	//2 SRAM (부호-크기)
#define HLS_REG_TORQUE_LIMIT	48	//2 SRAM
#define HLS_REG_LOCK			55	//1 SRAM 0=EPROM 쓰기 허용
#define HLS_REG_PRESENT_POS		56	//2 R
#define HLS_REG_PRESENT_SPEED	58	//2 R
#define HLS_REG_PRESENT_LOAD	60	//2 R
#define HLS_REG_PRESENT_VOLT	62	//1 R
#define HLS_REG_PRESENT_TEMP	63	//1 R
#define HLS_REG_MOVING			66	//1 R
#define HLS_REG_PRESENT_CURRENT	69	//2 R

#define HLS_MOTION_BLOCK_ADDR	41	//ACC, Pos(2), Torque(2), Speed(2) = 7바이트
#define HLS_MOTION_BLOCK_LEN	7
#define HLS_FEEDBACK_ADDR		56	//56~70 = 15바이트
#define HLS_FEEDBACK_LEN		15

#define HLS_MODE_POSITION		0
#define HLS_MODE_SPEED			1
#define HLS_MODE_TORQUE			2

#define HLS_POSITION_MAX		4095
#define HLS_NEUTRAL_POSITION	2048

#pragma pack(1)
/* 파싱된 패킷 (명령 패킷이면 code = INSTRUCTION, 응답이면 code = ERROR) */
typedef struct{
	uint8_t id;
	uint8_t length;
	uint8_t code;
	uint8_t param_cnt;
	uint8_t param[FT_MAX_PARAM];
	uint8_t checksum;
	uint8_t f_checksum_ok;
}ft_packet_t;

/* READ(56,15) 결과 디코딩 */
typedef struct{
	int16_t  position;
	int16_t  speed;
	int16_t  load;			//부호 = bit10 [확인필요]
	uint8_t  voltage;		//x0.1 V
	uint8_t  temperature;	//°C
	uint8_t  moving;
	int16_t  current;		//x6.5 mA [확인필요]
}hls_feedback_t;
#pragma pack()

/* 수신 상태 머신 */
typedef struct{
	uint8_t  state;
	uint8_t  body_remaining;
	uint8_t  sum;
	ft_packet_t pkt;
	uint32_t packet_cnt;		//완성 패킷 수 (체크섬 무관)
	uint32_t checksum_err_cnt;
	uint32_t discard_cnt;		//동기화 실패로 버린 바이트
}ft_parser_t;

/******************************************파서*********************************************/
void    ft_parser_init(ft_parser_t *p);
uint8_t ft_parser_feed(ft_parser_t *p, uint8_t data);		//1 = p->pkt에 패킷 완성 (f_checksum_ok 확인할 것)
uint8_t ft_parser_is_mid_packet(const ft_parser_t *p);

/******************************************빌더*********************************************/
uint8_t  ft_checksum(const uint8_t *body, uint16_t len);	//body = ID부터 마지막 PARAM까지
uint16_t ft_build_packet(uint8_t *out, uint8_t id, uint8_t inst, const uint8_t *param, uint8_t param_cnt);	//반환 = 패킷 길이, 0 = 실패
uint16_t ft_build_ping(uint8_t *out, uint8_t id);
uint16_t ft_build_read(uint8_t *out, uint8_t id, uint8_t addr, uint8_t cnt);
uint16_t ft_build_write(uint8_t *out, uint8_t id, uint8_t addr, const uint8_t *data, uint8_t len);
uint16_t ft_build_reg_write(uint8_t *out, uint8_t id, uint8_t addr, const uint8_t *data, uint8_t len);
uint16_t ft_build_action(uint8_t *out);
uint16_t ft_build_reset(uint8_t *out, uint8_t id);
uint16_t ft_build_sync_write(uint8_t *out, uint8_t addr, uint8_t data_len, const uint8_t *ids, const uint8_t *data, uint8_t servo_cnt);	//data = servo_cnt x data_len
uint16_t ft_build_sync_read(uint8_t *out, uint8_t addr, uint8_t cnt, const uint8_t *ids, uint8_t servo_cnt);

/* HLS 편의 함수 */
uint16_t ft_build_write_u8(uint8_t *out, uint8_t id, uint8_t addr, uint8_t value);
uint16_t ft_build_write_u16(uint8_t *out, uint8_t id, uint8_t addr, uint16_t value);
uint16_t ft_build_write_s16(uint8_t *out, uint8_t id, uint8_t addr, int16_t value);					//부호-크기
uint16_t ft_build_write_pos_ex(uint8_t *out, uint8_t id, uint8_t acc, uint16_t pos, int16_t torque, int16_t speed);	//41번지 7바이트
void     ft_fill_motion_block(uint8_t *block7, uint8_t acc, uint16_t pos, int16_t torque, int16_t speed);
uint8_t  hls_decode_feedback(const ft_packet_t *pkt, hls_feedback_t *fb);							//READ(56,15) 응답 -> 구조체. 1 = 성공

/******************************************데이터 표현*********************************************/
uint16_t ft_encode_signed(int16_t v);		//부호-크기: -500 -> 0x81F4
int16_t  ft_decode_signed(uint16_t raw);
int16_t  ft_decode_load(uint16_t raw);		//bit10 부호 [확인필요]
void     ft_put_u16(uint8_t *p, uint16_t v);	//리틀엔디언
uint16_t ft_get_u16(const uint8_t *p);

#endif
