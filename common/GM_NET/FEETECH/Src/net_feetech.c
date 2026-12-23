#include "net_feetech.h"
#include <string.h>
/*************************************************
fail : net_feetech.c
Feetech(HLS/STS) 서보 버스 프로토콜 - 패킷 빌드/파싱
4계층중 network층에 해당 (전송은 dl_uart)
**************************************************/

enum{
	FT_ST_HEADER1 = 0,
	FT_ST_HEADER2,
	FT_ST_ID,
	FT_ST_LENGTH,
	FT_ST_BODY,
};

/******************************************데이터 표현*********************************************/
uint16_t ft_encode_signed(int16_t v)
{
	if(v < 0){
		uint16_t mag = (uint16_t)(-(int32_t)v);
		if(mag > 0x7FFF) mag = 0x7FFF;
		return (uint16_t)(mag | 0x8000);
	}
	return (uint16_t)v;
}

int16_t ft_decode_signed(uint16_t raw)
{
	if(raw & 0x8000) return (int16_t)(-(int32_t)(raw & 0x7FFF));
	return (int16_t)raw;
}

int16_t ft_decode_load(uint16_t raw)
{
	if(raw & 0x0400) return (int16_t)(-(int32_t)(raw & 0x03FF));
	return (int16_t)(raw & 0x03FF);
}

void ft_put_u16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v & 0xFF);
	p[1] = (uint8_t)(v >> 8);
}

uint16_t ft_get_u16(const uint8_t *p)
{
	return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
/******************************************데이터 표현*********************************************/
/******************************************체크섬 / 빌더*********************************************/
uint8_t ft_checksum(const uint8_t *body, uint16_t len)
{
	uint32_t sum = 0;
	for(uint16_t i = 0; i < len; i++) sum += body[i];
	return (uint8_t)(~sum);
}

/**
  * @brief  범용 명령 패킷 빌드
  * @param  out : FT_MAX_PACKET 이상 버퍼
  * @retval 패킷 길이, 0 = param 초과
  */
uint16_t ft_build_packet(uint8_t *out, uint8_t id, uint8_t inst, const uint8_t *param, uint8_t param_cnt)
{
	if(param_cnt > FT_MAX_PARAM) return 0;

	out[0] = FT_HEADER;
	out[1] = FT_HEADER;
	out[2] = id;
	out[3] = (uint8_t)(param_cnt + 2);
	out[4] = inst;
	if(param_cnt) memcpy(&out[5], param, param_cnt);
	out[5 + param_cnt] = ft_checksum(&out[2], (uint16_t)(3 + param_cnt));
	return (uint16_t)(6 + param_cnt);
}

uint16_t ft_build_ping(uint8_t *out, uint8_t id)
{
	return ft_build_packet(out, id, FT_INST_PING, 0, 0);
}

uint16_t ft_build_read(uint8_t *out, uint8_t id, uint8_t addr, uint8_t cnt)
{
	uint8_t param[2] = { addr, cnt };
	return ft_build_packet(out, id, FT_INST_READ, param, 2);
}

static uint16_t ft_build_write_like(uint8_t *out, uint8_t id, uint8_t inst, uint8_t addr, const uint8_t *data, uint8_t len)
{
	if(len + 1 > FT_MAX_PARAM) return 0;
	uint8_t param[FT_MAX_PARAM];
	param[0] = addr;
	if(len) memcpy(&param[1], data, len);
	return ft_build_packet(out, id, inst, param, (uint8_t)(len + 1));
}

uint16_t ft_build_write(uint8_t *out, uint8_t id, uint8_t addr, const uint8_t *data, uint8_t len)
{
	return ft_build_write_like(out, id, FT_INST_WRITE, addr, data, len);
}

uint16_t ft_build_reg_write(uint8_t *out, uint8_t id, uint8_t addr, const uint8_t *data, uint8_t len)
{
	return ft_build_write_like(out, id, FT_INST_REG_WRITE, addr, data, len);
}

uint16_t ft_build_action(uint8_t *out)
{
	return ft_build_packet(out, FT_BROADCAST_ID, FT_INST_ACTION, 0, 0);
}

uint16_t ft_build_reset(uint8_t *out, uint8_t id)
{
	return ft_build_packet(out, id, FT_INST_RESET, 0, 0);
}

/**
  * @brief  SYNC WRITE: FF FF FE LEN 83 ADDR DATALEN [ID1 D..] [ID2 D..] ... CHK
  *         LEN = (DATALEN + 1) x servo_cnt + 4
  */
uint16_t ft_build_sync_write(uint8_t *out, uint8_t addr, uint8_t data_len, const uint8_t *ids, const uint8_t *data, uint8_t servo_cnt)
{
	uint16_t param_cnt = (uint16_t)(2 + (data_len + 1) * servo_cnt);
	if(servo_cnt == 0 || param_cnt > FT_MAX_PARAM) return 0;

	uint8_t param[FT_MAX_PARAM];
	param[0] = addr;
	param[1] = data_len;
	uint16_t o = 2;
	for(uint8_t i = 0; i < servo_cnt; i++){
		param[o++] = ids[i];
		memcpy(&param[o], &data[i * data_len], data_len);
		o += data_len;
	}
	return ft_build_packet(out, FT_BROADCAST_ID, FT_INST_SYNC_WRITE, param, (uint8_t)param_cnt);
}

uint16_t ft_build_sync_read(uint8_t *out, uint8_t addr, uint8_t cnt, const uint8_t *ids, uint8_t servo_cnt)
{
	if(servo_cnt == 0 || (2 + servo_cnt) > FT_MAX_PARAM) return 0;
	uint8_t param[FT_MAX_PARAM];
	param[0] = addr;
	param[1] = cnt;
	memcpy(&param[2], ids, servo_cnt);
	return ft_build_packet(out, FT_BROADCAST_ID, FT_INST_SYNC_READ, param, (uint8_t)(2 + servo_cnt));
}
/******************************************체크섬 / 빌더*********************************************/
/******************************************HLS 편의 함수*********************************************/
uint16_t ft_build_write_u8(uint8_t *out, uint8_t id, uint8_t addr, uint8_t value)
{
	return ft_build_write(out, id, addr, &value, 1);
}

uint16_t ft_build_write_u16(uint8_t *out, uint8_t id, uint8_t addr, uint16_t value)
{
	uint8_t d[2];
	ft_put_u16(d, value);
	return ft_build_write(out, id, addr, d, 2);
}

uint16_t ft_build_write_s16(uint8_t *out, uint8_t id, uint8_t addr, int16_t value)
{
	return ft_build_write_u16(out, id, addr, ft_encode_signed(value));
}

void ft_fill_motion_block(uint8_t *block7, uint8_t acc, uint16_t pos, int16_t torque, int16_t speed)
{
	block7[0] = acc;
	ft_put_u16(&block7[1], pos);
	ft_put_u16(&block7[3], ft_encode_signed(torque));
	ft_put_u16(&block7[5], ft_encode_signed(speed));
}

/**
  * @brief  위치 제어 한 패킷: 41번지부터 [ACC, PosL, PosH, TrqL, TrqH, SpdL, SpdH] (공식 WritePosEx)
  */
uint16_t ft_build_write_pos_ex(uint8_t *out, uint8_t id, uint8_t acc, uint16_t pos, int16_t torque, int16_t speed)
{
	uint8_t block[HLS_MOTION_BLOCK_LEN];
	ft_fill_motion_block(block, acc, pos, torque, speed);
	return ft_build_write(out, id, HLS_MOTION_BLOCK_ADDR, block, HLS_MOTION_BLOCK_LEN);
}

/**
  * @brief  READ(56, 15) 응답 파라미터 -> 피드백 구조체
  *         오프셋: Pos(0~1) Speed(2~3) Load(4~5) Volt(6) Temp(7) (8~9) Moving(10) (11~12) Current(13~14)
  */
uint8_t hls_decode_feedback(const ft_packet_t *pkt, hls_feedback_t *fb)
{
	if(pkt->param_cnt < HLS_FEEDBACK_LEN) return 0;
	const uint8_t *p = pkt->param;
	fb->position    = ft_decode_signed(ft_get_u16(&p[0]));
	fb->speed       = ft_decode_signed(ft_get_u16(&p[2]));
	fb->load        = ft_decode_load(ft_get_u16(&p[4]));
	fb->voltage     = p[6];
	fb->temperature = p[7];
	fb->moving      = p[10];
	fb->current     = ft_decode_signed(ft_get_u16(&p[13]));
	return 1;
}
/******************************************HLS 편의 함수*********************************************/
/******************************************파서*********************************************/
void ft_parser_init(ft_parser_t *p)
{
	memset(p, 0, sizeof(ft_parser_t));
	p->state = FT_ST_HEADER1;
}

uint8_t ft_parser_is_mid_packet(const ft_parser_t *p)
{
	return (p->state != FT_ST_HEADER1) ? 1 : 0;
}

static void ft_parser_resync(ft_parser_t *p)
{
	p->state = FT_ST_HEADER1;
	p->body_remaining = 0;
}

/**
  * @brief  바이트 1개 처리. FF FF ID LEN [LEN바이트] 상태 머신.
  *         명령/응답 패킷 모두 같은 프레임이므로 code에 INSTRUCTION 또는 ERROR가 들어온다.
  * @retval 1 = p->pkt 완성 (체크섬 불일치도 반환하므로 f_checksum_ok 확인)
  */
uint8_t ft_parser_feed(ft_parser_t *p, uint8_t data)
{
	switch(p->state){
	case FT_ST_HEADER1:
		if(data == FT_HEADER) p->state = FT_ST_HEADER2;
		else p->discard_cnt++;
		return 0;

	case FT_ST_HEADER2:
		if(data == FT_HEADER) p->state = FT_ST_ID;
		else{ p->discard_cnt += 2; ft_parser_resync(p); }
		return 0;

	case FT_ST_ID:
		if(data == FT_HEADER){ p->discard_cnt++; return 0; }		//FF FF FF ... : 앞 FF 버림
		p->pkt.id = data;
		p->sum = data;
		p->state = FT_ST_LENGTH;
		return 0;

	case FT_ST_LENGTH:
		if(data < FT_MIN_LENGTH || data > FT_MAX_LENGTH){
			p->discard_cnt += 3;
			ft_parser_resync(p);
			return 0;
		}
		p->pkt.length = data;
		p->pkt.param_cnt = 0;
		p->body_remaining = data;		//code + param(len-2) + checksum
		p->sum += data;
		p->state = FT_ST_BODY;
		return 0;

	case FT_ST_BODY:
		p->body_remaining--;
		if(p->body_remaining == 0){
			//마지막 바이트 = 체크섬
			p->pkt.checksum = data;
			p->pkt.f_checksum_ok = ((uint8_t)(~p->sum) == data) ? 1 : 0;
			p->packet_cnt++;
			if(!p->pkt.f_checksum_ok) p->checksum_err_cnt++;
			ft_parser_resync(p);
			return 1;
		}
		p->sum += data;
		if(p->body_remaining == (uint8_t)(p->pkt.length - 1)){
			p->pkt.code = data;			//첫 body 바이트 = INSTRUCTION 또는 ERROR
		}
		else{
			p->pkt.param[p->pkt.param_cnt++] = data;
		}
		return 0;

	default:
		ft_parser_resync(p);
		return 0;
	}
}
/******************************************파서*********************************************/
