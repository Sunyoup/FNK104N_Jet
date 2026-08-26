#include <stdio.h>
#include <unity.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "bsp_i2c.h"
#include "bsp_display.h"
#include "bsp_touch.h"

#define EXAMPLE_LCD_H_RES 320
#define EXAMPLE_LCD_V_RES 480

#define EXAMPLE_LCD_BIT_PER_PIXEL 16
#define LCD_BUFFER_SIZE EXAMPLE_LCD_H_RES*EXAMPLE_LCD_V_RES*EXAMPLE_LCD_BIT_PER_PIXEL/8

#define TEST_DELAY_TIME_MS (3000)

static char *TAG = "FNK0104N_Jet";

esp_lcd_panel_io_handle_t io_handle = NULL;
esp_lcd_panel_handle_t panel_handle = NULL;

touch_data_t touch_data;
bool touch_pressed = false;

uint16_t *fb[2];
uint16_t *depth = NULL;
int draw_idx = 0;

StaticSemaphore_t lcd_sem_buffer;
volatile SemaphoreHandle_t lcd_trans_done_sem = NULL;

void jet_render_task(void *pvParameters);
void JetExample(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height);
//void test_draw(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height);
void drawBitmap(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height);

uint16_t swap_bytes_16(uint16_t val) {
    return ((val >> 8) | (val << 8)) ;
    //return ((val & 0x00FF) << 8) | ((val & 0xFF00) >> 8);
}

typedef struct {
    esp_lcd_panel_handle_t panel_handle;
    uint32_t width;
    uint32_t height;
} jet_task_args_t;

#include "Jet.hpp"
using namespace Renderer;

extern "C" void app_main(void)
{

    // 세마포어 생성 직전에 출력해 보기
    //printf("Free heap before semaphore creation: %ld bytes\n", esp_get_free_heap_size());
    //printf("Free internal heap: %d bytes\n", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    // 정적 할당 방식으로 세마포어 생성 (힙 메모리를 쓰지 않음)
    lcd_trans_done_sem = xSemaphoreCreateBinaryStatic(&lcd_sem_buffer);
    // 동적 할당.
    //lcd_trans_done_sem = xSemaphoreCreateBinary();
    if (lcd_trans_done_sem == NULL) {
        ESP_LOGI(TAG, "lcd_trans_done_sem = xSemaphoreCreateBinary() failed.");
        return;
    } else {
        ESP_LOGI(TAG, "lcd_trans_done_sem = xSemaphoreCreateBinary() done.");
    }

    i2c_master_bus_handle_t i2c_bus_handle = bsp_i2c_init();

    bsp_display_init(&io_handle, &panel_handle, LCD_BUFFER_SIZE);
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_handle, true, true));

    bsp_touch_init(i2c_bus_handle, EXAMPLE_LCD_V_RES,EXAMPLE_LCD_H_RES , 3 /* 1 */);
    memset(&touch_data, 0x0, sizeof(touch_data_t));
    touch_pressed = false;

    // swap_xy is not supported by ST77922.
    //ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel_handle, false));
    
    bsp_display_brightness_init();
    bsp_display_set_brightness(100);
    //bsp_touch_init(i2c_bus_handle, EXAMPLE_LCD_V_RES,EXAMPLE_LCD_H_RES , 1);

    fb[0] = (uint16_t *)heap_caps_malloc(LCD_BUFFER_SIZE, MALLOC_CAP_DMA|MALLOC_CAP_SPIRAM );
    TEST_ASSERT_NOT_NULL(fb[0]);
    fb[1] = (uint16_t *)heap_caps_malloc(LCD_BUFFER_SIZE, MALLOC_CAP_DMA|MALLOC_CAP_SPIRAM );
    TEST_ASSERT_NOT_NULL(fb[1]);

    depth = (uint16_t *)heap_caps_malloc(ZBUFFER_STRIDE((int32_t)EXAMPLE_LCD_H_RES)*(int32_t)EXAMPLE_LCD_V_RES, MALLOC_CAP_DMA|MALLOC_CAP_SPIRAM );
    TEST_ASSERT_NOT_NULL(depth);

    JetExample(panel_handle, EXAMPLE_LCD_H_RES, EXAMPLE_LCD_V_RES);
    //test_draw(panel_handle, EXAMPLE_LCD_H_RES, EXAMPLE_LCD_V_RES);

    //vTaskDelay(pdMS_TO_TICKS(TEST_DELAY_TIME_MS));

    //vSemaphoreDelete(lcd_trans_done_sem);
    //free(fb);

}

static void nonlvgl_touchpad_read(touch_data_t *touch_data)
//static void touchpad_read(lv_indev_drv_t *indev_drv, lv_indev_data_t *data)
{
    //static uint16_t last_x = 0;
    //static uint16_t last_y = 0;
    /*Save the pressed coordinates and the state*/
    bsp_touch_read();
    if (bsp_touch_get_coordinates(touch_data))
    {
        //last_x = touch_data->coords[0].x;
        //last_y = touch_data->coords[0].y;
        if (touch_pressed == false) {
            touch_pressed = true;
        }
        //printf("x: %d, y: %d\n", last_x, last_y);
    } else {
        if (touch_pressed == true) {
            touch_pressed = false;
        }
        return;
    }
}

void JetExample(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height)
{
    // 태스크 인자 구조체 동적 할당 및 세팅
    jet_task_args_t *task_args = (jet_task_args_t *)malloc(sizeof(jet_task_args_t));
    if (task_args != NULL) {
        task_args->panel_handle = panel_handle;
        task_args->width = EXAMPLE_LCD_H_RES;
        task_args->height = EXAMPLE_LCD_V_RES;

        // Core 1에 높은 우선순위로 태스크 생성 후 구조체 포인터 전달
        xTaskCreatePinnedToCore(
            jet_render_task,        // 태스크 함수
            "jet_render_task",      // 태스크 이름
            1024 * 8,               // 스택 크기
            (void *)task_args,      // 인자 구조체 포인터 주입!
            5,                      // 우선순위
            NULL,                   // 태스크 핸들
            1                       // Core 1 고정
        );
    } else {
        ESP_LOGE(TAG, "Task args allocation failed");
    }

    ESP_LOGI("JetExample", "JetExample done.");

    // JetExample 은 여기서 끝.  
    // 할당된 fb, depth, 태스크 등은 백그라운드에서 계속 유지됩니다.
    vTaskDelete(NULL);
}

void jet_render_task(void *pvParameters)
{
    // app_main 또는 jet_render_task 진입 직후
    // 첫번째 루프의 xSemaphoreTake가 바로 통과되도록 Give 실행
    xSemaphoreGive(lcd_trans_done_sem);

    // void* 포인터를 원래 구조체 포인터로 캐스팅하여 인자 추출
    jet_task_args_t *args = (jet_task_args_t *)pvParameters;

    //esp_lcd_panel_handle_t panel = args->panel_handle;
    uint32_t width = args->width;
    uint32_t height = args->height;

    // 동적 할당된 구조체 메모리는 값을 다 복사했으므로 바로 해제 (메모리 누수 방지)
    free(args);

    // 🚀 FPS 계산용 변수 선언
    uint32_t frame_count = 0;
    uint32_t last_time = int64_t(esp_timer_get_time() / 1000); // 현재 밀리초 구하기

    ESP_LOGI("JetTask", "Jet Render Task Started on Core %d (%dx%d)",
             xPortGetCoreID(), (int32_t)width, (int32_t)height);

    Scene  scene(fb[draw_idx], depth, (int32_t)width, (int32_t)height);
    //scene.setBackcolor(0x0000);          // RGB565 clear colour (black)
    scene.setBackcolor(0xffff);          // RGB565 clear colour (white)
    scene.setClearBuffer(true);

    Camera camera;
    camera.setPosition(0, 0, -500);      // world units
    camera.setFOV((int32_t)75, (int32_t)width);
    camera.nearPlane = 16;
    camera.farPlane  = 8192;
    scene.setCamera(&camera);

    DirectionalLight sun(Vector3{45, 35, 0}, Color{255, 245, 220}, 220);
    AmbientLight     amb(Color{40, 48, 64});
    scene.setDirectionalLight(&sun);
    scene.setAmbientLight(&amb);

    Material red(swap_bytes_16(0xF800));                // RGB565: bright red
    Material green(swap_bytes_16(0x07E0));                // RGB565: bright green
    Material blue(swap_bytes_16(0x001F));                // RGB565: bright blue
    red.shadingMode = ShadingMode::GOURAUD;

    //Object* cube = Primitives::createCube(200, 200, 200, &red);
    //cube->setPosition(0, 0, 100);
    //scene.addObject(cube);
    Object* cube = Primitives::createCube(100, 100, 100, &red);
    cube->setPosition(0, 0, 200);
    scene.addObject(cube);
    Object* plane = Primitives::createPlane(500, 500, &green);
    cube->setPosition(0, 10, 0);
    scene.addObject(plane);
    Object* sphere = Primitives::createSphere(50, 12/*16*/, &blue);
    cube->setPosition(200, 0, 0);
    scene.addObject(sphere);

    // ===================================================
    // 🎥 [1] 터치 및 카메라 제어용 상태 변수
    // ===================================================
    static int16_t prev_touch_x = 0;
    static int16_t prev_touch_y = 0;
    static bool was_touched = false;

    // 멀티터치(핀치 줌) 상태 변수
    static float prev_pinch_dist = 0.0f;
    static bool is_multi_touch = false;

    // 카메라 위치/거리 제어 변수
    float cam_distance = 500.0f; // 카메라와 원점 사이의 거리
    float cam_angle_x  = 0.0f;   // 좌우 회전 각도 (Yaw)
    float cam_angle_y  = 0.0f;   // 상하 회전 각도 (Pitch)

    // Per-frame: rotate, render, push the buffer to your display.
    for (;;) {

        // 1. 터치 패드 데이터 읽기
        nonlvgl_touchpad_read(&touch_data);
        //if (touch_pressed == true) {
        //    for(int i = 0; i < touch_data.touch_num; i++) {
        //        printf("id:%02d x:%3d y:%3d ", i, touch_data.coords[i].x, touch_data.coords[i].y);
        //    }
        //    printf("\n");
        //}

        // 2. 터치 입력 분기 처리 (1개 손가락 vs 2개 이상 손가락)
        if (touch_pressed && touch_data.touch_num > 0) {

            // ----------------------------------------------------
            // ✌️ [A] 멀티터치 (2개 이상): 확대 / 축소 (Pinch-to-Zoom)
            // ----------------------------------------------------
            if (touch_data.touch_num >= 2) {
                int16_t x0 = touch_data.coords[0].x;
                int16_t y0 = touch_data.coords[0].y;
                int16_t x1 = touch_data.coords[1].x;
                int16_t y1 = touch_data.coords[1].y;

                // 두 점 사이의 피타고라스 거리 계산
                float dx = (float)(x0 - x1);
                float dy = (float)(y0 - y1);
                float current_dist = sqrtf(dx * dx + dy * dy);

                if (is_multi_touch) {
                    // 이전 프레임과의 거리 차이
                    float dist_diff = current_dist - prev_pinch_dist;

                    // 두 손가락이 멀어지면(dist_diff > 0) -> 카메라 거리 줄임 (확대)
                    // 두 손가락이 좁아지면(dist_diff < 0) -> 카메라 거리 늘림 (축소)
                    cam_distance -= dist_diff * 1.5f; // 1.5f는 줌 감도 (조절 가능)

                    // 줌 제한 범위 설정 (최대 확대 / 최대 축소)
                    if (cam_distance < 150.0f)  cam_distance = 150.0f;  // 너무 가까우면 단면이 잘림
                    if (cam_distance > 2000.0f) cam_distance = 2000.0f; // 너무 멀어지면 사방이 잘림
                }

                prev_pinch_dist = current_dist;
                is_multi_touch = true;
                was_touched = false; // 멀티터치 중에는 회전 로직 튀지 않도록 초기화
            }
            // ----------------------------------------------------
            // ☝️ [B] 싱글터치 (1개): 화면 회전 (Rotate)
            // ----------------------------------------------------
            else if (touch_data.touch_num == 1) {

                // 멀티터치에서 1개 손가락으로 전환된 순간 회전 튐 방지
                if (is_multi_touch) {
                    is_multi_touch = false;
                    was_touched = false;
                }

                int16_t current_x = touch_data.coords[0].x;
                int16_t current_y = touch_data.coords[0].y;

                if (was_touched) {
                    int16_t dx = current_x - prev_touch_x;
                    int16_t dy = current_y - prev_touch_y;

                    cam_angle_x += dy * 0.01f;
                    cam_angle_y += dx * 0.01f;

                    if (cam_angle_y > 1.4f)  cam_angle_y = 1.4f;
                    if (cam_angle_y < -1.4f) cam_angle_y = -1.4f;
                }

                prev_touch_x = current_x;
                prev_touch_y = current_y;
                was_touched = true;
            }
        } else {
            // 손가락을 모두 떼었을 때 플래그 해제
            was_touched = false;
            is_multi_touch = false;
        }

        // ===================================================
        // 🎥 [2] 삼각함수 기반 구면(Orbital) 좌표계 계산
        // ===================================================
        int32_t cam_x = (int32_t)(cam_distance * sinf(cam_angle_x) * cosf(cam_angle_y));
        int32_t cam_y = (int32_t)(cam_distance * sinf(cam_angle_y));
        int32_t cam_z = (int32_t)(-cam_distance * cosf(cam_angle_x) * cosf(cam_angle_y));

        // 계산된 3D 좌표로 카메라 이동
        camera.setPosition(cam_x, cam_y, cam_z);

        ////cube->rotate(0, 1, 0);           // 1 degree per frame around Y
        ////cube->rotate(3, 4, 5);
        cube->rotate(1, 1, 0);
        sphere->rotate(0, 1, 1);
        plane->rotate(1, 0, 1);
        scene.render();                  // colour buffer now contains the frame

        // -----------------------------------------------------------
        // 2. [동기화] "다음으로 교체할 버퍼"가 이전 DMA 전송을 마쳤는지 확인
        //    (첫 번째 프레임에서는 이전 전송이 없으므로 바이패스하도록 세마포어 미리 Give 필요)
        // -----------------------------------------------------------
        if (xSemaphoreTake(lcd_trans_done_sem, pdMS_TO_TICKS(1000)) != pdTRUE) {
            ESP_LOGE(TAG, "LCD DMA Timeout!");
        }

        drawBitmap(panel_handle, width, height);

        // Circulate frame buffer
        draw_idx = 1 - draw_idx;
        scene.setFramebuffer(fb[draw_idx]);

        // 🚀 프레임 카운트 증가
        frame_count++;

        // 현재 시간 측정
        uint32_t current_time = int64_t(esp_timer_get_time() / 1000);

        // 1초(1000ms)가 경과했는지 체크
        if (current_time - last_time >= 1000) {
            // 터미널에 FPS 출력
            ESP_LOGI("JetFPS", "Current FPS: %lu", frame_count);

            // 변수 초기화
            frame_count = 0;
            last_time = current_time;
        }
    }
}

/*
void test_draw(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height)
{
    ESP_LOGI(TAG, "test_draw.");

    int bar_width = width / 5;
    uint16_t colors[5] = {
        0xF800, // Red
        0x07E0, // Green
        0x001F, // Blue
        0xFFFF, // White
        0x0000  // Black
    };

    for (int i = 0; i < 5; i++) {
        colors[i] = swap_bytes_16(colors[i]);
    }

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int bar_idx = x / bar_width;
            if (bar_idx > 4) bar_idx = 4;
            fb[y * width + x] = colors[bar_idx];
        }
    }

    drawBitmap(panel_handle, width, height);
}
*/

void drawBitmap(esp_lcd_panel_handle_t panel_handle, uint32_t width, uint32_t height)
{

    //ESP_LOGI(TAG, "esp_lcd_panel_draw_bitmap() - 1");
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel_handle, 0, 0, width, height, fb[draw_idx]));
    //ESP_LOGI(TAG, "esp_lcd_panel_draw_bitmap() - 1 done.");

    // [대기 부] 전송 완료 콜백이 세마포어를 줄 때까지 Task를 Block 상태로 대기
    // 최대 1초(1000ms) 동안 대기하며, 전송이 끝나면 즉시 아래로 넘어감
    //while(1) {
    //    if (lcd_trans_done_sem == NULL) {
    //    //    ESP_LOGI(TAG, "1. lcd_trans_done_sem is NULL.");
    //        break;
    //    }
    //
    //    if (xSemaphoreTake(lcd_trans_done_sem, pdMS_TO_TICKS(1000)) == pdTRUE) {
    //        // 이 블록 안으로 들어왔다면 화면 전송이 완전히 끝난 시점입니다.
    //        // 여기에 버퍼를 재사용하거나(Recycle), 다음 프레임을 그리는 로직을 작성합니다.
    //        //ESP_LOGI(TAG, "esp_lcd_panel_draw_bitmap() - 1 complete.");
    //        return;
    //    } else {
    //        // 타임아웃 발생 (전송 에러 또는 하드웨어 문제 가능성)
    //        ESP_LOGI(TAG, "esp_lcd_panel_draw_bitmap() - 1 HUNG.");
    //        vSemaphoreDelete(lcd_trans_done_sem);
    //        free(fb[0]); free(fb[1]); free(depth);
    //        return;
    //    }
    //}

    /* Below is not supported by ESP-IDF v5.5.3. v6.x supports this. 
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap_2d(panel_handle,
        0, 0, width-1, height/2-1, // Souce start & end
        fb,
        width, height/2, // size
        0, 0, width-1, height/2-1)); // Target start & end
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap_2d(panel_handle,
        0, height/2, width-1, height,
        fb,
        width, height/2,
        0, height/2, width-1, height));
    */

    //vSemaphoreDelete(lcd_trans_done_sem);
    //free(fb);
}

