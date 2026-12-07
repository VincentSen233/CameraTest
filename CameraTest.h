#pragma once
#pragma execution_character_set("utf-8")
#include "ui_CameraTest.h"
#include <QtWidgets/QMainWindow>
#include "MvCamera.h"
#include<QThread>
#include<atomic>
#include<QByteArray>
#define CONNNECT_MODE 0
#define TRIGGER_MODE 1
enum triggerMode
{
    Connnect_Mode,
    Trigger_Mode,
};
class CameraTest : public QMainWindow
{
    Q_OBJECT

public:
    CameraTest(QWidget *parent = nullptr);
    ~CameraTest();

    float m_exposure = 0.0f;
    float m_gain = 0.0f;
    float m_frame = 0.0f;
    int m_camera_index = 0;
    QString m_camera_name;
    bool m_soft_trigger = false;   //true: 触发源用 Software   false: 用 Line0
    int m_trigger_mode = Connnect_Mode; //0: 连续 1: 软触发
    void find();
    void open();
    void close();
    void close_camera();
    void connect_init(); //链接数据
    void data_init();//数据初始化
    CMvCamera m_camera;//定义相机类型
    MV_CC_DEVICE_INFO_LIST  m_stDeviceList; //相机列表
    void enable_controls(bool bIsCameraReady);
    bool m_bOpenDevice = false;          //【必须初始化】否则是栈上垃圾值，会误判成"已打开"
    std::atomic<bool> m_bStartGrabbing{ false }; //取图线程也在读，用原子量避免被编译器优化进寄存器
    std::atomic<bool> m_bThreadState{ false };   //控制线程的状态

    void get_parameter();  //获取相机参数
    int get_trigger_mode();//获取触发模式
    int get_exposure_time();
    int get_gain();
    int get_frame_rate();

    int set_gain();
    int set_exposure_time();
    int apply_trigger_mode();   //把界面上的连续/触发选择真正写进相机
    void grapThreadProcess(); //循环抓取图像的函数 利用到线程的概念
    QImage frameToImage(MV_FRAME_OUT &frame); //把 SDK 的一帧转成 QImage（含 Bayer 等格式转换）
    QThread * m_pGrabThread = nullptr; //取图的线程
    QImage m_image;
    QByteArray m_convertBuf;   //像素格式转换用的缓冲区，复用避免每帧 new
    //定义一下信号
signals:
    void image_ready(QImage img);

public slots:
    void on_pushButton_close_clicked();
    void on_pushButton_save_clicked();
    void on_pushButton_start_clicked();
    void on_pushButton_stop_clicked();
    void on_pushButton_soft_trriger_clicked();   //界面上有按钮，但之前没有对应的槽
    void on_lineEdit_exposure_textChanged(const QString &arg1);
    void on_lineEdit_gain_textChanged(const QString &arg1);
    void on_lineEdit_frame_textChanged(const QString &arg1);
    void on_comboBox_camera_list_currentIndexChanged(const QString& arg1);
    void on_checkBox_soft_trigger_stateChanged(int arg1);
    void on_radioButton_connect_clicked();
    void on_radioButton_trigger_clicked();
    void on_image_ready(const QImage& img);


private:
    Ui::CameraTestClass ui;
};
