#include "CameraTest.h"
#include <QMessageBox>
#include <QDebug>
#include <QThread>
#include <QDateTime>
#include <cstring>

CameraTest::CameraTest(QWidget *parent)
    : QMainWindow(parent)
{
    ui.setupUi(this);
    connect_init();
    data_init();
}

CameraTest::~CameraTest()
{
    //析构时不能再走 close_camera()：那里会弹模态框，关窗口时会卡住
    m_bThreadState = false;
    if (m_pGrabThread)
    {
        if (m_bStartGrabbing)
            m_camera.StopGrabbing();     //让阻塞中的 GetImageBuffer 立刻返回
        m_pGrabThread->wait(3000);
        delete m_pGrabThread;
        m_pGrabThread = nullptr;
    }
    if (m_bOpenDevice)
    {
        m_camera.Close();
        m_bOpenDevice = false;
    }
}

void CameraTest::connect_init()
{
    connect(ui.pushButton_find, &QPushButton::clicked, this, &CameraTest::find);
    connect(ui.pushButton_open, &QPushButton::clicked, this, &CameraTest::open);
    connect(this, &CameraTest::image_ready, this, &CameraTest::on_image_ready, Qt::QueuedConnection);
};

void CameraTest::data_init()
{
    m_exposure = 0.0f;
    m_gain = 0.0f;
    m_frame = 0.0f;
    m_trigger_mode = Connnect_Mode;
    m_soft_trigger = false;

    //状态量必须显式初始化，否则是栈/堆上的残留值，
    //一旦 m_bStartGrabbing 残留成 true，点"开始采集"会在第 221 行直接 return，什么都不做
    m_bOpenDevice = false;
    m_bStartGrabbing = false;
    m_bThreadState = false;
    m_pGrabThread = nullptr;
    memset(&m_stDeviceList, 0, sizeof(m_stDeviceList));

    //初始填值时屏蔽信号：setText 会触发 textChanged -> SetFloatValue，
    //而此时相机根本没打开，对空句柄写参数没有意义
    ui.lineEdit_exposure->blockSignals(true);
    ui.lineEdit_gain->blockSignals(true);
    ui.lineEdit_frame->blockSignals(true);
    ui.lineEdit_exposure->setText(QString::number(m_exposure));
    ui.lineEdit_gain->setText(QString::number(m_gain));
    ui.lineEdit_frame->setText(QString::number(m_frame));
    ui.lineEdit_exposure->blockSignals(false);
    ui.lineEdit_gain->blockSignals(false);
    ui.lineEdit_frame->blockSignals(false);

    //默认走连续采集，和 open() 里强制下发的 TriggerMode=Off 保持一致
    ui.checkBox_soft_trigger->setCheckState(Qt::Unchecked);
    ui.radioButton_connect->setChecked(true);
    //给图像区一个最小尺寸，否则布局可能把它压成一条缝，画出来只有几十像素高
    ui.label_display->setMinimumSize(320, 240);
    ui.label_display->setAlignment(Qt::AlignCenter);
    //全部设置为不可见
    enable_controls(false);
};

void CameraTest::find()
{
    ui.comboBox_camera_list->clear();
    int nRet = CMvCamera::EnumDevices(MV_GIGE_DEVICE | MV_USB_DEVICE, &m_stDeviceList);
    if (nRet != MV_OK)
    {
        QMessageBox::warning(this, "提示", QString("查找设备失败 %1").arg(QString::number(nRet, 16)));
        return;
    }
    if (m_stDeviceList.nDeviceNum == 0)
    {
        QMessageBox::warning(this, "警告", "未找到相机");
        return;
    }
    for (unsigned int i = 0; i < m_stDeviceList.nDeviceNum; i++)
    {
        MV_CC_DEVICE_INFO *pDeviceInfo = m_stDeviceList.pDeviceInfo[i]; //获取设备信息
        if (NULL == pDeviceInfo)
        {
            continue;
        }
        //strMsg 必须每轮重置，否则 USB 相机分支为空时会沿用上一台 GigE 相机的文字
        QString strMsg;
        if (pDeviceInfo->nTLayerType == MV_GIGE_DEVICE)//解析相机的连接类型 如果是网口相机
        {
            //ip地址  10.64.27.129
            int nIp1 = ((pDeviceInfo->SpecialInfo.stGigEInfo.nCurrentIp & 0xff000000) >> 24);
            int nIp2 = ((pDeviceInfo->SpecialInfo.stGigEInfo.nCurrentIp & 0x00ff0000) >> 16);
            int nIp3 = ((pDeviceInfo->SpecialInfo.stGigEInfo.nCurrentIp & 0x0000ff00) >> 8);
            int nIp4 = (pDeviceInfo->SpecialInfo.stGigEInfo.nCurrentIp & 0x000000ff);

            //获取名字 const是因为不想被修改
            const char* chUserDefindName = ((const char*)pDeviceInfo->SpecialInfo.stGigEInfo.chUserDefinedName);
            QString UserName;
            bool bHasUserName = (chUserDefindName != nullptr && chUserDefindName[0] != '\0');
            if (bHasUserName)
            {
                UserName = QString::fromLocal8Bit(chUserDefindName); //将前面的获取的指针转换成QString
            }
            else //如果不存在 则自定义一个新的
            {
                //格式化 制造商名称 型号名称  序列号
                UserName = QString("%1 %2 (%3)")
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stGigEInfo.chManufacturerName))
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stGigEInfo.chModelName))
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stGigEInfo.chSerialNumber));
            }
            strMsg = QString("[%1]GIGE相机: %2 (%3.%4.%5.%6)").arg(i).arg(UserName).arg(nIp1).arg(nIp2).arg(nIp3).arg(nIp4);
        }
        else if (pDeviceInfo->nTLayerType == MV_USB_DEVICE)//如果是USB相机
        {
            const char* chUserDefindName = ((const char*)pDeviceInfo->SpecialInfo.stUsb3VInfo.chUserDefinedName);
            QString UserName;
            bool bHasUserName = (chUserDefindName != nullptr && chUserDefindName[0] != '\0');
            if (bHasUserName)
            {
                UserName = QString::fromLocal8Bit(chUserDefindName);
            }
            else
            {
                UserName = QString("%1 %2 (%3)")
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stUsb3VInfo.chManufacturerName))
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stUsb3VInfo.chModelName))
                    .arg(QString::fromLocal8Bit((const char*)pDeviceInfo->SpecialInfo.stUsb3VInfo.chSerialNumber));
            }
            strMsg = QString("[%1]USB相机: %2").arg(i).arg(UserName);
        }
        else
        {
            strMsg = QString("[%1]未知类型相机").arg(i);
        }
        ui.comboBox_camera_list->addItem(strMsg);
    }
    //当有多个相机的时候 选择第一个
    ui.comboBox_camera_list->setCurrentIndex(0);
    enable_controls(true);
}


void CameraTest::open()
{
    int nIndex = ui.comboBox_camera_list->currentIndex();//获取下拉框相机索引
    if (nIndex < 0 || nIndex >= (int)m_stDeviceList.nDeviceNum
        || m_stDeviceList.pDeviceInfo[nIndex] == nullptr)
    {
        QMessageBox::warning(this, "提示", "请选择相机");
        return;
    }
    if (m_bOpenDevice)
    {
        return;   //已经打开了，别重复 Open
    }

    MV_CC_DEVICE_INFO *pDeviceInfo = m_stDeviceList.pDeviceInfo[nIndex];
    int nRet = m_camera.Open(pDeviceInfo);//看一下返回值有无报错
    if (nRet != MV_OK)
    {
        m_camera.Close();
        QMessageBox::critical(this, "错误", QString("打开失败 %1 %2").arg(nIndex).arg(QString::number(nRet, 16)));
        return;
    }

    //网口相机：不设包大小，大分辨率下会丢包甚至取不到帧（虚拟相机走内存，不受影响）
    if (pDeviceInfo->nTLayerType == MV_GIGE_DEVICE)
    {
        unsigned int nPacketSize = 0;
        if (m_camera.GetOptimalPacketSize(&nPacketSize) == MV_OK && nPacketSize > 0)
        {
            int nPacketRet = m_camera.SetIntValue("GevSCPPacketSize", nPacketSize);
            qDebug() << "[相机] 最佳包大小" << nPacketSize
                     << (nPacketRet == MV_OK ? "设置成功" : "设置失败");
        }
        else
        {
            qDebug() << "[相机] 获取最佳包大小失败，沿用相机当前值";
        }
    }

    //关键：必须显式下发连续采集。
    //界面上的两个单选按钮以前只改了成员变量，从来没写进相机，
    //所以相机实际用哪种触发方式完全取决于上次谁在 MVS 里改过——
    //如果被存成 TriggerMode=On，GetImageBuffer 就会一直返回 0x80000007，一帧都不出。
    nRet = m_camera.SetEnumValueByString("AcquisitionMode", "Continuous");
    if (nRet != MV_OK)
        qDebug() << "[相机] 设 AcquisitionMode 失败" << QString::number(nRet, 16);

    nRet = m_camera.SetEnumValueByString("TriggerMode", "Off");
    if (nRet != MV_OK)
    {
        qDebug() << "[相机] 设 TriggerMode 失败" << QString::number(nRet, 16);
        QMessageBox::warning(this, "提示",
            QString("设置连续采集失败(%1)，相机可能仍在触发模式，将取不到图").arg(QString::number(nRet, 16)));
    }

    m_bOpenDevice = true; //告知用户设备已经打开
    m_bStartGrabbing = false;
    enable_controls(true);
    get_parameter();
}

void  CameraTest::enable_controls(bool bIsCameraReady)
{
    ui.pushButton_open->setEnabled(m_bOpenDevice ? false : bIsCameraReady);//这是个判断m_bOpenDevice是否为真, 如果为真则返回false，否则返回true
    //如果 m_bOpenDevice 是 true（设备已经打开了），那么 ? 前面的条件成立，返回 false。意思是：设备一旦打开，打开按钮就禁用。
    // // 如果 m_bOpenDevice 是 false（设备没打开），返回 bIsCameraReady。意思是：只要相机准备就绪，就可以点打开。
    ui.pushButton_close->setEnabled((m_bOpenDevice && bIsCameraReady) ? true : false);
    ui.pushButton_start->setEnabled((m_bStartGrabbing && bIsCameraReady) ? false : m_bOpenDevice);
    ui.pushButton_stop->setEnabled(m_bStartGrabbing ? true : false);
    ui.pushButton_save->setEnabled(m_bOpenDevice ? true : false);
    ui.radioButton_connect->setEnabled(m_bOpenDevice ? true : false);
    ui.radioButton_trigger->setEnabled(m_bOpenDevice ? true : false);
    ui.checkBox_soft_trigger->setEnabled(m_bOpenDevice ? true : false);
    ui.pushButton_soft_trriger->setEnabled(m_bOpenDevice ? true : false);
    ui.lineEdit_exposure->setEnabled(m_bOpenDevice ? true : false);
    ui.lineEdit_gain->setEnabled(m_bOpenDevice ? true : false);
    ui.lineEdit_frame->setEnabled(false);   //帧率是相机回报的结果值，不该让用户改
}

void CameraTest::close_camera()
{
    //先停采集，再关设备：顺序反了的话，取图线程会拿着已经销毁的句柄继续 GetImageBuffer
    if (m_bStartGrabbing)
    {
        on_pushButton_stop_clicked();
    }

    if (m_bOpenDevice)
    {
        int nRet = m_camera.Close();
        if (nRet != MV_OK)
            qDebug() << "[相机] 关闭失败" << QString::number(nRet, 16);
    }
    m_bOpenDevice = false;//相机状态关闭
    ui.label_display->clear();
    enable_controls(true);
}

void CameraTest::on_pushButton_close_clicked()
{
    close_camera();
    QMessageBox::information(this, "提示", "相机已关闭");
}

void CameraTest::on_pushButton_save_clicked()
{
    if (m_image.isNull())
    {
        QMessageBox::warning(this, "提示", "还没有图像，先开始采集");
        return;
    }
    QString path = QString("D:/test_%1.bmp")
        .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    if (m_image.save(path, "BMP"))
        QMessageBox::information(this, "提示", QString("保存成功\n%1").arg(path));
    else
        QMessageBox::warning(this, "提示", QString("保存失败\n%1").arg(path));
}

void CameraTest::on_pushButton_start_clicked()
{
    //判断这个设备有无启动
    if (m_bOpenDevice == false || m_bStartGrabbing == true)
    {
        return;
    }

    //1. 先把相机数据流开起来。
    //   顺序很重要：以前是先起线程再 StartGrabbing，线程会先空转；
    //   更麻烦的是 StartGrabbing 失败时线程已经跑起来了，没人回收。
    int nRet = m_camera.StartGrabbing();
    if (nRet != MV_OK)
    {
        qDebug() << "[相机] StartGrabbing 失败" << QString::number(nRet, 16);
        QMessageBox::critical(this, "错误", QString("开始采集失败 %1").arg(QString::number(nRet, 16)));
        return;
    }

    //2. 数据流开了，再启动取图线程
    m_bStartGrabbing = true;
    m_bThreadState = true;
    m_pGrabThread = QThread::create([this]() { grapThreadProcess(); });
    if (!m_pGrabThread)
    {
        m_bThreadState = false;
        m_bStartGrabbing = false;
        m_camera.StopGrabbing();
        QMessageBox::critical(this, "错误", "创建取图线程失败");
        return;
    }
    m_pGrabThread->setObjectName("GrabThread");
    m_pGrabThread->start();

    enable_controls(true);
    qDebug() << "[相机] 开始采集";
}

void CameraTest::on_pushButton_stop_clicked()
{
    //判断这个设备有无启动
    if (m_bOpenDevice == false || m_bStartGrabbing == false)
    {
        return;
    }

    //1. 通知取图线程退出
    m_bThreadState = false;

    //2. 停数据流。必须放在 wait() 之前：停流会让阻塞中的 GetImageBuffer 立即返回，
    //   线程才能马上退出；执行顺序反了就要白等一个完整的超时（以前是 1 秒，界面会卡一下）
    int nRet = m_camera.StopGrabbing();
    if (nRet != MV_OK)
        qDebug() << "[相机] StopGrabbing 失败" << QString::number(nRet, 16);

    //3. 等线程真正结束再删，否则是野线程
    if (m_pGrabThread)
    {
        if (!m_pGrabThread->wait(3000))
        {
            qDebug() << "[相机] 取图线程 3 秒未退出，强制终止";
            m_pGrabThread->terminate();
            m_pGrabThread->wait();
        }
        delete m_pGrabThread;
        m_pGrabThread = nullptr;
    }

    m_bStartGrabbing = false;
    enable_controls(true);
    qDebug() << "[相机] 停止采集";
}

void CameraTest::on_pushButton_soft_trriger_clicked()
{
    if (!m_bOpenDevice || !m_bStartGrabbing)
    {
        QMessageBox::warning(this, "提示", "相机没打开或没在采集中");
        return;
    }
    int nRet = m_camera.CommandExecute("TriggerSoftware");
    if (nRet != MV_OK)
        qDebug() << "[相机] 软触发失败" << QString::number(nRet, 16);
}

//把一帧 SDK 数据转成 QImage。原代码只认 Mono8 和 RGB8，其余格式全落进空分支被丢弃，
//彩色相机（BayerRG8/BayerGB8）就是这样"取到了图但界面不动"的。
QImage CameraTest::frameToImage(MV_FRAME_OUT &frame)
{
    const int w = frame.stFrameInfo.nWidth;
    const int h = frame.stFrameInfo.nHeight;
    const MvGvspPixelType pt = frame.stFrameInfo.enPixelType;

    if (w <= 0 || h <= 0 || frame.pBufAddr == NULL)
        return QImage();

    if (pt == PixelType_Gvsp_Mono8)
        return QImage(frame.pBufAddr, w, h, w, QImage::Format_Grayscale8).copy();

    if (pt == PixelType_Gvsp_RGB8_Packed)
        return QImage(frame.pBufAddr, w, h, w * 3, QImage::Format_RGB888).copy();

    if (pt == PixelType_Gvsp_BGR8_Packed)
        return QImage(frame.pBufAddr, w, h, w * 3, QImage::Format_BGR888).copy();

    //其余格式（BayerRG8 / BayerGB8 / Mono10 / YUV422…）统一交给 SDK 转成 RGB8
    const unsigned int nNeedSize = (unsigned int)w * (unsigned int)h * 3u;
    if ((unsigned int)m_convertBuf.size() < nNeedSize)
        m_convertBuf.resize((int)nNeedSize);

    MV_CC_PIXEL_CONVERT_PARAM stCvtParam = { 0 };
    stCvtParam.nWidth = (unsigned short)w;
    stCvtParam.nHeight = (unsigned short)h;
    stCvtParam.enSrcPixelType = pt;
    stCvtParam.pSrcData = frame.pBufAddr;
    stCvtParam.nSrcDataLen = frame.stFrameInfo.nFrameLen;
    stCvtParam.enDstPixelType = PixelType_Gvsp_RGB8_Packed;
    stCvtParam.pDstBuffer = (unsigned char*)m_convertBuf.data();
    stCvtParam.nDstBufferSize = (unsigned int)m_convertBuf.size();

    int nRet = m_camera.ConvertPixelType(&stCvtParam);
    if (nRet == MV_OK && stCvtParam.nDstLen > 0)
    {
        return QImage((unsigned char*)m_convertBuf.data(), w, h, w * 3, QImage::Format_RGB888).copy();
    }

    qDebug() << "[取图] 像素格式转换失败 源格式" << QString::number((unsigned int)pt, 16)
             << "错误码" << QString::number(nRet, 16);

    //退路：Bayer 和 8bit 单通道直接按灰度显示，至少让画面能出来，便于继续排查
    if (pt == PixelType_Gvsp_BayerRG8 || pt == PixelType_Gvsp_BayerGB8 ||
        pt == PixelType_Gvsp_BayerGR8 || pt == PixelType_Gvsp_BayerBG8)
    {
        return QImage(frame.pBufAddr, w, h, w, QImage::Format_Grayscale8).copy();
    }
    return QImage();
}

void CameraTest::grapThreadProcess() //循环抓取图像的函数 利用到线程的概念
{
    int nFailCount = 0;

    while (m_bThreadState)
    {
        //首先判断是否进入抓图状态
        if (!m_bStartGrabbing)
        {
            QThread::msleep(10);
            continue;
        }

        //取得一帧的图像
        // ch:主动获取一帧图像数据 | en:Get one frame initiatively
        MV_FRAME_OUT strImageframeInfo = { 0 };
        int nRet = m_camera.GetImageBuffer(&strImageframeInfo, 500);
        if (nRet != MV_OK)
        {
            // 0x80000007 = MV_E_NODATA：超时没拿到帧，不是致命错误，继续等下一帧。
            // 这里必须留 sleep，否则 while 会空转把 CPU 跑满（之前 CPU 100% 就是这么来的）
            if (++nFailCount == 5)
                qDebug() << "[取图] 连续 5 次没拿到帧，错误码" << QString::number(nRet, 16)
                         << "（检查 TriggerMode 是否为 Off、网口包大小/防火墙）";
            QThread::msleep(20);
            continue;
        }
        nFailCount = 0;

        QImage img = frameToImage(strImageframeInfo);

        m_camera.FreeImageBuffer(&strImageframeInfo);   //取完必须释放，否则很快就没缓存可用了

        if (!img.isNull())
        {
            //刷新页面
            emit image_ready(img);
        }
    }
    qDebug() << "[取图] 线程退出";
}


void CameraTest::on_image_ready(const QImage & img)
{
    m_image = img;   //存原图，"保存"按钮存的是全分辨率，不是缩小后的

    QPixmap pixmap = QPixmap::fromImage(m_image);
    if (ui.label_display->width() > 10 && ui.label_display->height() > 10)
    {
        pixmap = pixmap.scaled(ui.label_display->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    ui.label_display->setPixmap(pixmap);
}

void CameraTest::on_lineEdit_exposure_textChanged(const QString& arg1)
{
    m_exposure = arg1.toFloat();
    set_exposure_time();
};
void CameraTest::on_lineEdit_gain_textChanged(const QString& arg1)
{
    m_gain = arg1.toFloat();
    set_gain();
};
void CameraTest::on_lineEdit_frame_textChanged(const QString& arg1)
{
    m_frame = arg1.toFloat();
};

void CameraTest::on_comboBox_camera_list_currentIndexChanged(const QString& arg1)
{
    m_camera_name = arg1;
};

void CameraTest::on_checkBox_soft_trigger_stateChanged(int arg1)
{
    m_soft_trigger = (arg1 == Qt::Checked);//Qt的宏定义 选中

    //只有在"触发模式"下这个勾选才有意义：勾上=软件触发，不勾=接外部 IO 线触发
    if (m_bOpenDevice && m_trigger_mode == Trigger_Mode)
    {
        int nRet = m_camera.SetEnumValueByString("TriggerSource", m_soft_trigger ? "Software" : "Line0");
        if (nRet != MV_OK)
            qDebug() << "[相机] 设 TriggerSource 失败" << QString::number(nRet, 16);
    }
}

void CameraTest::on_radioButton_connect_clicked()
{
    m_trigger_mode = Connnect_Mode;
    apply_trigger_mode();
};

void CameraTest::on_radioButton_trigger_clicked()
{
    m_trigger_mode = Trigger_Mode;
    apply_trigger_mode();
}

//把界面上的选择真正写进相机。以前这两个按钮只改了成员变量，相机完全不知道
int CameraTest::apply_trigger_mode()
{
    if (!m_bOpenDevice)
        return MV_OK;

    int nRet = MV_OK;
    if (m_trigger_mode == Trigger_Mode)
    {
        nRet = m_camera.SetEnumValueByString("TriggerMode", "On");
        if (nRet != MV_OK)
            qDebug() << "[相机] 设 TriggerMode=On 失败" << QString::number(nRet, 16);
        else
        {
            nRet = m_camera.SetEnumValueByString("TriggerSource", m_soft_trigger ? "Software" : "Line0");
            if (nRet != MV_OK)
                qDebug() << "[相机] 设 TriggerSource 失败" << QString::number(nRet, 16);
        }
        qDebug() << "[相机] 切换为触发模式" << (m_soft_trigger ? "(软件触发)" : "(外部 IO 触发)");
    }
    else
    {
        nRet = m_camera.SetEnumValueByString("TriggerMode", "Off");
        if (nRet != MV_OK)
            qDebug() << "[相机] 设 TriggerMode=Off 失败" << QString::number(nRet, 16);
        qDebug() << "[相机] 切换为连续采集";
    }
    return nRet;
}

void CameraTest::get_parameter()
{
    int nRet = get_trigger_mode();
    if (nRet != MV_OK)
        qDebug() << "[相机] 获取触发模式失败" << QString::number(nRet, 16);

    nRet = get_exposure_time();
    if (nRet != MV_OK)
        qDebug() << "[相机] 获取曝光失败" << QString::number(nRet, 16);

    nRet = get_gain();
    if (nRet != MV_OK)
        qDebug() << "[相机] 获取增益失败" << QString::number(nRet, 16);

    nRet = get_frame_rate();
    if (nRet != MV_OK)
        qDebug() << "[相机] 获取帧率失败" << QString::number(nRet, 16);
}

int CameraTest::get_trigger_mode()
{
    MVCC_ENUMVALUE stEnumValue = { 0 };
    int nRet = m_camera.GetEnumValue("TriggerMode", &stEnumValue);
    if (nRet != MV_OK)
    {
        return nRet;
    }
    m_trigger_mode = stEnumValue.nCurValue;
    qDebug() << "[相机] 当前触发模式 =" << (m_trigger_mode == MV_TRIGGER_MODE_ON ? "On(等触发)" : "Off(连续采集)");
    if (m_trigger_mode == MV_TRIGGER_MODE_ON)
    {
        ui.radioButton_trigger->setChecked(true);
    }
    else
    {
        ui.radioButton_connect->setChecked(true);
    }
    return MV_OK;
}
int CameraTest::get_exposure_time()
{
    MVCC_FLOATVALUE stFloatValue = { 0 };
    int nRet = m_camera.GetFloatValue("ExposureTime", &stFloatValue);
    if (nRet != MV_OK)
    {
        return nRet;
    }
    m_exposure = stFloatValue.fCurValue;
    //屏蔽信号，避免 setText 又触发 textChanged 去回写一次相机
    ui.lineEdit_exposure->blockSignals(true);
    ui.lineEdit_exposure->setText(QString::number(m_exposure));
    ui.lineEdit_exposure->blockSignals(false);
    return MV_OK;
}
int CameraTest::get_gain()
{
    MVCC_FLOATVALUE stFloatValue = { 0 };
    int nRet = m_camera.GetFloatValue("Gain", &stFloatValue);
    if (nRet != MV_OK)
    {
        return nRet;
    }
    m_gain = stFloatValue.fCurValue;
    ui.lineEdit_gain->blockSignals(true);
    ui.lineEdit_gain->setText(QString::number(m_gain));
    ui.lineEdit_gain->blockSignals(false);
    return MV_OK;
}


int CameraTest::set_gain()
{
    if (!m_bOpenDevice)
        return MV_OK;   //相机没打开就写参数，是往空句柄上写
    int nRet = m_camera.SetFloatValue("Gain", m_gain);
    if (nRet != MV_OK)
    {
        qDebug() << "[相机] 设增益失败" << QString::number(nRet, 16);
        return nRet;
    }
    return MV_OK;
}
int CameraTest::set_exposure_time()
{
    if (!m_bOpenDevice)
        return MV_OK;
    int nRet = m_camera.SetFloatValue("ExposureTime", m_exposure);
    if (nRet != MV_OK)
    {
        qDebug() << "[相机] 设曝光失败" << QString::number(nRet, 16);
        return nRet;
    }
    return MV_OK;
}


int CameraTest::get_frame_rate()
{
    MVCC_FLOATVALUE stFloatValue = { 0 };
    int nRet = m_camera.GetFloatValue("ResultingFrameRate", &stFloatValue);
    if (nRet != MV_OK)
    {
        return nRet;
    }
    m_frame = stFloatValue.fCurValue;
    ui.lineEdit_frame->blockSignals(true);
    ui.lineEdit_frame->setText(QString::number(m_frame));
    ui.lineEdit_frame->blockSignals(false);
    return MV_OK;
}
