#include "../player/subtitleChannel.h"
#include "../player/subtitleEngine.h"
#include "../player/subtitleOverlay.h"
#include "../player/videoScreen.h"
#include "../player/playback.h"
#include "../player/playerWindow.h"
#include <QtWidgets>
#include <QtTest/QTest>
#include <cstdio>

namespace {
template<class F> bool waitFor(F predicate,int timeout=10000) {
    QElapsedTimer timer;timer.start();
    while(!predicate() && timer.elapsed()<timeout) QTest::qWait(10);
    return predicate();
}
QImage capture(videoScreen &screen) {
    const auto rect=screen.videoRect();
    const auto local=rect.topLeft()-screen.screen()->geometry().topLeft();
    return screen.screen()->grabWindow(0,local.x(),local.y(),rect.width(),rect.height()).toImage();
}
int differences(const QImage &a,const QImage &b) {
    if(a.size()!=b.size())return -1;
    int count=0;
    for(int y=0;y<a.height();++y)for(int x=0;x<a.width();++x) {
        auto c=a.pixelColor(x,y),d=b.pixelColor(x,y);
        if(abs(c.red()-d.red())+abs(c.green()-d.green())+abs(c.blue()-d.blue())>60)++count;
    }
    return count;
}
}

int main(int argc,char **argv) {
    QApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc,argv);setvbuf(stdout,nullptr,_IONBF,0);
    app.setOrganizationName("WYPlayerTests");app.setApplicationName("Subtitles");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,QDir::currentPath()+"/subtitle-test-settings");
    QSettings settings;settings.clear();
    bool ok=true;
    auto check=[&](bool value,const char *name){printf("%s %s\n",value?"PASS":"FAIL",name);ok&=value;};
    const auto verifyText=[&](const char *path,qint64 ms,bool fonts) {
        if(!QFileInfo::exists(path)){printf("SKIP optional %s\n",path);return;}
        AVFormatContext *input=nullptr;
        if(avformat_open_input(&input,path,nullptr,nullptr)<0 || avformat_find_stream_info(input,nullptr)<0){check(false,path);return;}
        auto source=subtitleChannel::describe(*input,av_find_best_stream(input,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0));
        subtitleEngine engine(source);AVPacket *packet=av_packet_alloc();
        while(av_read_frame(input,packet)>=0) {engine.submit(*packet);av_packet_unref(packet);}
        std::vector<subtitleBitmap> images;
        engine.render(source->tracks.front().index,ms,{640,360},source->videoSize,true,images);
        check(!images.empty(),path);
        if(fonts)check(!source->fonts.isEmpty(),"Matroska font attachments copied into independent font library");
        av_packet_free(&packet);avformat_close_input(&input);
    };
    verifyText("subtitle-movtext.mp4",1000,false);
    verifyText("subtitle-webvtt.mkv",1000,false);
    verifyText("subtitle-origin.mkv",8000,false);
    verifyText("subtitle-font.mkv",1000,true);
    const auto file=QFileInfo(argc>1?QString::fromLocal8Bit(argv[1]):"subtitle-sample.mkv").absoluteFilePath();
    {
        printf("CLOCK AND BOUNDS\n");
        AVFormatContext *input=nullptr;
        if(avformat_open_input(&input,file.toUtf8().constData(),nullptr,nullptr)<0 || avformat_find_stream_info(input,nullptr)<0)return 2;
        auto source=subtitleChannel::describe(*input,av_find_best_stream(input,AVMEDIA_TYPE_VIDEO,-1,-1,nullptr,0));
        avformat_close_input(&input);
        QWidget root;root.resize(720,450);root.setStyleSheet("background:rgb(20,80,140)");root.show();root.winId();
        auto channel=std::make_shared<subtitleChannel>();channel->configure(source);
        auto overlay=std::make_unique<subtitleOverlay>(&root,channel);
        QString error;
        QObject::connect(overlay.get(),&subtitleOverlay::unavailable,&root,[&](QString reason){error=reason;});
        overlay->synchronize(QRect(root.mapToGlobal(QPoint()),root.size()),true);
        auto send=[&](qint64 start,qint64 duration,const char *text) {
            AVPacket *packet=av_packet_alloc();av_new_packet(packet,int(strlen(text)));memcpy(packet->data,text,strlen(text));
            packet->stream_index=source->tracks.front().index;
            packet->pts=av_rescale_q(start,AVRational{1,1000},source->tracks.front().timeBase);
            packet->duration=av_rescale_q(duration,AVRational{1,1000},source->tracks.front().timeBase);
            channel->submit(*packet);av_packet_free(&packet);
        };
        channel->setPlaybackState(true,1,false);send(0,1000,"Warm up fonts");channel->present(0,{640,360},1000);
        check(waitFor([&]{return overlay->hasContent();}),"standalone subtitle module needs no video renderer");
        send(10500,1000,"Cue within a held video frame");
        channel->present(10000,{640,360},2000);channel->setPlaybackState(false,1,false);
        check(waitFor([&]{return !overlay->hasContent();},400),"new media clock clears previous cue");
        check(waitFor([&]{return overlay->hasContent();},1200),"low-frame-rate subtitles start within the held frame");
        channel->setPlaybackState(true,1,false);QTest::qWait(700);
        check(overlay->hasContent(),"pause freezes the interpolated subtitle clock");
        channel->setPlaybackState(false,2,false);
        check(waitFor([&]{return !overlay->hasContent();},1200),"double speed also advances held-frame subtitle end time");
        channel->setPlaybackState(false,1,true);channel->present(10000,{640,360},2000);QTest::qWait(650);
        check(!overlay->hasContent(),"full-speed mode does not invent wall-clock subtitle progress");
        channel->present(10600,{640,360},2000);
        check(waitFor([&]{return overlay->hasContent();}),"full-speed subtitles follow the presented media timestamp");
        channel->invalidate();check(waitFor([&]{return !overlay->hasContent();}),"seek discontinuity clears standalone subtitle output");
        AVPacket bad{};bad.stream_index=source->tracks.front().index;bad.size=8*1024*1024+1;
        channel->submit(bad);check(waitFor([&]{return !error.isEmpty();}),"oversized subtitle queue fails independently and reports a reason");
        check(channel->selected()==-1 && root.isVisible(),"subtitle resource limit leaves the application responsive");
        overlay.reset();root.close();
    }
    for(int backend=0;backend<5;++backend) {
        printf("BACKEND %d\n",backend);
        QWidget root;root.setWindowFlag(Qt::WindowStaysOnTopHint);root.resize(900,570);
        auto *layout=new QVBoxLayout(&root);auto *screen=new videoScreen;layout->addWidget(screen);
        root.show();root.winId();QTest::qWait(100);
        auto *surface=screen->open(backend==2);
        auto channel=std::make_shared<subtitleChannel>();
        std::unique_ptr<subtitleOverlay> overlay;
        playbackSession session(file,static_cast<decoderBackend>(backend),surface,false);
        session.setSubtitleChannel(channel);session.setPaused(true);session.setVolume(0);
        QString error;bool tracks=false;
        QObject::connect(&session,&playbackSession::result,&root,[&](QString message){printf("session: %s\n",message.toUtf8().constData());});
        QObject::connect(&session,&playbackSession::subtitlesReady,&root,[&]{
            const auto source=channel->source();
            check(source && source->tracks.size()==2,"enumerates both embedded text tracks");
            check(source && source->tracks.front().label.contains("zho") && source->tracks.front().preferred,"metadata includes language and default disposition");
            overlay=std::make_unique<subtitleOverlay>(&root,channel);
            QObject::connect(overlay.get(),&subtitleOverlay::unavailable,&root,[&](QString reason){error=reason;printf("SUBTITLE ERROR: %s\n",reason.toUtf8().constData());});
            overlay->synchronize(screen->videoRect(),true);tracks=true;
        });
        session.seekTo(1000);session.start();
        check(waitFor([&]{return tracks && (overlay->hasContent() || !error.isEmpty());}),"independent worker displays text over paused video");
        if(!error.isEmpty() || !overlay || !overlay->hasContent()) {
            session.stop();session.wait();overlay.reset();QTest::qWait(50);continue;
        }
        QTest::qWait(100);
        printf("picture rect %d,%d %dx%d screen %s\n",screen->videoRect().x(),screen->videoRect().y(),screen->videoRect().width(),screen->videoRect().height(),screen->screen()->name().toUtf8().constData());
        auto first=capture(*screen);first.save(QString("subtitle-window-%1.png").arg(backend));
        const auto frames=session.presentedFrames();QTest::qWait(250);
        check(session.presentedFrames()==frames,"subtitle worker does not advance paused video");
        const int second=channel->source()->tracks[1].index;
        channel->select(second);QTest::qWait(500);check(overlay->hasContent(),"selected ASS track has visible glyphs");auto styled=capture(*screen);
        printf("switch pixel differences=%d\n",differences(first,styled));
        check(differences(first,styled)>150,"track switching while paused changes actual desktop pixels");
        styled.save(QString("subtitle-ass-%1.png").arg(backend));
        channel->select(-1);check(waitFor([&]{return !overlay->hasContent();}),"off clears subtitle immediately");
        QTest::qWait(100);auto empty=capture(*screen);
        empty.save(QString("subtitle-off-%1.png").arg(backend));
        printf("off pixel differences=%d\n",differences(styled,empty));
        check(differences(styled,empty)>150,"transparent overlay preserves the underlying video");
        channel->select(channel->source()->tracks.front().index);
        check(waitFor([&]{return overlay->hasContent();}),"re-enable restores cached cue without re-reading file");
        session.seekTo(9000);check(waitFor([&]{return session.positionMs()>=9000 && !overlay->hasContent();}),"seek clears expired text in a cue gap");
        session.seekTo(11000);check(waitFor([&]{return session.positionMs()>=11000 && overlay->hasContent();}),"forward seek displays the current cue");
        session.seekTo(27000);check(waitFor([&]{return session.positionMs()>=27000 && !overlay->hasContent();}),"later seek removes long cue");
        session.seekTo(15000);check(waitFor([&]{return session.positionMs()>=15000 && session.positionMs()<16000 && overlay->hasContent();}),"backward seek restores a long cached cue");
        root.showFullScreen();screen->setFullscreenVideo(true);QTest::qWait(150);overlay->synchronize(screen->videoRect(),true);QTest::qWait(150);
        check(overlay->geometry()==screen->videoRect() && overlay->hasContent(),"fullscreen uses actual picture geometry without changing aspect ratio");
        capture(*screen).save(QString("subtitle-fullscreen-%1.png").arg(backend));
        overlay->synchronize(screen->videoRect(),false);check(!overlay->isVisible(),"minimized/hidden playback hides subtitle window");
        root.showNormal();screen->setFullscreenVideo(false);QTest::qWait(100);overlay->synchronize(screen->videoRect(),true);
        check(waitFor([&]{return overlay->isVisible() && overlay->hasContent();}),"restoring playback restores subtitle layer");
        session.setPlaybackRate(2);session.setPaused(false);
        check(waitFor([&]{return session.positionMs()>15500;}),"subtitle module permits normal audio/video resume at double speed");
        session.setPaused(true);session.stop();check(session.wait(10000),"stop joins playback with subtitles enabled");
        overlay.reset();QTest::qWait(50);root.close();
        check(error.isEmpty(),"subtitle worker and GPU context release without an error");
    }
    {
        printf("PLAYER UI\n");
        playerWindow root;root.show();
        auto *decoder=root.findChild<QComboBox *>("decoderBackend");
        decoder->setCurrentIndex(decoder->findData(4));root.requestFile(file);
        auto *choice=root.findChild<QComboBox *>("subtitleTrack");
        auto *menu=root.findChild<QPushButton *>("subtitleMenu");
        check(waitFor([&]{return choice->count()==3;}),"settings and transport expose embedded subtitle selection");
        check(menu->isEnabled() && menu->menu()->actions().size()==3,"transport subtitle menu contains off and both tracks");
        check(choice->currentIndex()==1,"default subtitle track is selected automatically");
        choice->setCurrentIndex(2);
        check(menu->menu()->actions()[2]->isChecked(),"settings selection and transport menu stay synchronized");
        QTest::qWait(800);
        root.screen()->grabWindow(0).save("subtitle-player-ui.png");
        root.close();check(waitFor([&]{return !root.isVisible();}),"closing player joins subtitle worker before destroying its window");QTest::qWait(50);
    }
    {
        playerWindow root;root.show();root.requestFile(file);
        auto *choice=root.findChild<QComboBox *>("subtitleTrack");
        check(waitFor([&]{return choice->count()==3;}),"reopen restores subtitle tracks");
        check(choice->currentIndex()==2,"subtitle choice is remembered for this file");
        auto *menu=root.findChild<QPushButton *>("subtitleMenu");menu->menu()->actions().front()->trigger();
        check(choice->currentIndex()==0,"transport off action updates settings selection");
        root.close();check(waitFor([&]{return !root.isVisible();}),"stop works while subtitles are off");QTest::qWait(50);
    }
    {
        playerWindow root;root.show();root.requestFile(file);
        auto *choice=root.findChild<QComboBox *>("subtitleTrack");
        check(waitFor([&]{return choice->count()==3;}),"second reopen completes");
        check(choice->currentIndex()==0,"explicit off selection is remembered");
        root.close();check(waitFor([&]{return !root.isVisible();}),"repeated player destruction completes");QTest::qWait(50);
    }
    return ok?0:1;
}
